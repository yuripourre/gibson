// The Wi-Fi networks in range from the WLAN API. Since Windows 11 24H2 this
// needs Location access for desktop apps; without it the API says ACCESS_DENIED.

#include "WifiScan.h"

#include "NeighbourParsers.h"

#include <glib.h>
#include <winsock2.h>
#include <windows.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <wlanapi.h>

#include "WinPort.h"

#include <algorithm>
#include <string>
#include <vector>

namespace Gibson
{
    namespace
    {
        constexpr DWORD ClientVersion = 2;
        // dBm to 0..100 as Windows itself shows it: -100 dBm is none, -50 full.
        int StrengthFromRssi(LONG rssi)
        {
            return static_cast<int>(std::clamp((rssi + 100) * 2, 0L, 100L));
        }

        std::string Security(const WLAN_BSS_ENTRY& entry, const WLAN_AVAILABLE_NETWORK* network)
        {
            if (network != nullptr)
            {
                switch (network->dot11DefaultAuthAlgorithm)
                {
                case DOT11_AUTH_ALGO_80211_OPEN:
                    return network->bSecurityEnabled ? "WEP" : "Open";
                case DOT11_AUTH_ALGO_WPA:
                case DOT11_AUTH_ALGO_WPA_PSK:
                    return "WPA";
                case DOT11_AUTH_ALGO_RSNA:
                case DOT11_AUTH_ALGO_RSNA_PSK:
                    return "WPA2";
                default:
                    // WPA3 (SAE, and its enterprise forms) have values past these in newer SDKs.
                    return network->dot11DefaultAuthAlgorithm >= 8 ? "WPA3" : "WPA2";
                }
            }
            return (entry.usCapabilityInformation & 0x10) != 0 ? "WPA2" : "Open";
        }
    }

    WifiScan ScanWifi(bool requestScan)
    {
        WifiScan scan;
        DWORD version = 0;
        HANDLE client = nullptr;
        if (WlanOpenHandle(ClientVersion, nullptr, &version, &client) != ERROR_SUCCESS)
        {
            scan.problem = "The WLAN service is not running.";
            return scan;
        }
        PWLAN_INTERFACE_INFO_LIST interfaces = nullptr;
        if (WlanEnumInterfaces(client, nullptr, &interfaces) != ERROR_SUCCESS || interfaces == nullptr || interfaces->dwNumberOfItems == 0)
        {
            if (interfaces != nullptr)
            {
                WlanFreeMemory(interfaces);
            }
            WlanCloseHandle(client, nullptr);
            scan.problem = "This computer has no Wi-Fi adapter.";
            return scan;
        }
        std::vector<AccessPoint> points;
        bool denied = false;
        for (DWORD i = 0; i < interfaces->dwNumberOfItems; ++i)
        {
            const WLAN_INTERFACE_INFO& info = interfaces->InterfaceInfo[i];
            // Its alias ("Wi-Fi"), as the neighbour table names the interface.
            std::string iface;
            NET_LUID luid{};
            wchar_t alias[IF_MAX_STRING_SIZE + 1] = {};
            if (ConvertInterfaceGuidToLuid(&info.InterfaceGuid, &luid) == NO_ERROR && ConvertInterfaceLuidToAlias(&luid, alias, IF_MAX_STRING_SIZE) == NO_ERROR)
            {
                iface = Narrow(alias);
            }
            if (requestScan)
            {
                WlanScan(client, &info.InterfaceGuid, nullptr, nullptr, nullptr);
            }
            // The network it is on, to light it.
            std::string connected;
            DWORD size = 0;
            PWLAN_CONNECTION_ATTRIBUTES attributes = nullptr;
            if (info.isState == wlan_interface_state_connected &&
                WlanQueryInterface(client, &info.InterfaceGuid, wlan_intf_opcode_current_connection, nullptr, &size,
                    reinterpret_cast<PVOID*>(&attributes), nullptr) == ERROR_SUCCESS &&
                attributes != nullptr)
            {
                const DOT11_SSID& ssid = attributes->wlanAssociationAttributes.dot11Ssid;
                connected.assign(reinterpret_cast<const char*>(ssid.ucSSID), ssid.uSSIDLength);
                WlanFreeMemory(attributes);
            }
            PWLAN_AVAILABLE_NETWORK_LIST available = nullptr;
            const DWORD listed = WlanGetAvailableNetworkList(client, &info.InterfaceGuid, 0, nullptr, &available);
            denied = denied || listed == ERROR_ACCESS_DENIED;
            PWLAN_BSS_LIST bss = nullptr;
            const DWORD found = WlanGetNetworkBssList(client, &info.InterfaceGuid, nullptr, dot11_BSS_type_any, FALSE, nullptr, &bss);
            denied = denied || found == ERROR_ACCESS_DENIED;
            if (found == ERROR_SUCCESS && bss != nullptr)
            {
                for (DWORD b = 0; b < bss->dwNumberOfItems; ++b)
                {
                    const WLAN_BSS_ENTRY& entry = bss->wlanBssEntries[b];
                    AccessPoint point;
                    std::string name(reinterpret_cast<const char*>(entry.dot11Ssid.ucSSID), entry.dot11Ssid.uSSIDLength);
                    if (g_utf8_validate(name.data(), static_cast<gssize>(name.size()), nullptr))
                    {
                        point.ssid = std::move(name);
                    }
                    point.strength = StrengthFromRssi(entry.lRssi);
                    point.frequency = static_cast<int>(entry.ulChCenterFrequency / 1000);
                    const WLAN_AVAILABLE_NETWORK* network = nullptr;
                    for (DWORD n = 0; available != nullptr && n < available->dwNumberOfItems; ++n)
                    {
                        const DOT11_SSID& ssid = available->Network[n].dot11Ssid;
                        if (ssid.uSSIDLength == entry.dot11Ssid.uSSIDLength &&
                            std::equal(ssid.ucSSID, ssid.ucSSID + ssid.uSSIDLength, entry.dot11Ssid.ucSSID))
                        {
                            network = &available->Network[n];
                            break;
                        }
                    }
                    point.security = Security(entry, network);
                    point.active = !connected.empty() && point.ssid == connected;
                    point.iface = iface;
                    points.push_back(std::move(point));
                }
                WlanFreeMemory(bss);
            }
            if (available != nullptr)
            {
                WlanFreeMemory(available);
            }
        }
        WlanFreeMemory(interfaces);
        WlanCloseHandle(client, nullptr);
        if (points.empty() && denied)
        {
            scan.problem = "Windows did not let Gibson list the networks: turn on Location for desktop apps (Settings, Privacy & security, Location).";
            return scan;
        }
        scan.networks = MergeAccessPoints(points, MaxWifiNetworks);
        return scan;
    }
}
