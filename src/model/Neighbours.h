#pragma once

// What is around this computer on its network, as plain data for the
// landscape: the devices on the local network (Show Network Devices) and the
// Wi-Fi networks in range (Show Wi-Fi Networks). Both stay on this computer;
// nothing of it is sent to paired computers.

#include <string>
#include <vector>

namespace Gibson
{
    // A device seen on the local network (the kernel's neighbour table).
    struct NetworkDevice
    {
        // IPv4, as text.
        std::string address;
        // "aa:bb:cc:dd:ee:ff"; empty when not known.
        std::string mac;
        // From reverse DNS or mDNS; empty when it said nothing.
        std::string name;
        // From the MAC's OUI ("Raspberry Pi Trading Ltd"), "private address" for
        // a randomised one, empty when not listed.
        std::string vendor;
        // The interface it was seen on ("wlp44s0f0").
        std::string iface;
        // It is this network's default gateway.
        bool router{};
        // When it was last in the table, in seconds since the epoch.
        double lastSeen{};
        // What a TV or cast device says it is (DeviceInfo): "Sony BRAVIA KD-50X85J",
        // and its software, "Cast 3.72.446070, no update waiting · Sony API 5.7.0".
        std::string model{};
        std::string software{};
        // What its owner called it in the Google Home app ("Family Room Sala").
        std::string label{};
        // What Check This Device found wrong ("Open: ADB (Android debugging) (5555)");
        // empty when it was not checked or nothing was.
        std::string warning{};
        bool operator==(const NetworkDevice&) const = default;
    };

    // A Wi-Fi network in range, its access points taken together.
    struct WifiNetwork
    {
        // "(hidden)" for one that does not say its name.
        std::string ssid;
        // 0..100, of its strongest access point.
        int strength{};
        // MHz of that access point (2412, 5180...); 0 when not known.
        int frequency{};
        // "Open", "WEP", "WPA", "WPA2", "WPA3" or "WPA2/WPA3".
        std::string security;
        // This computer is on it, through `iface` ("wlp44s0f0"; empty when not on it).
        bool connected{};
        std::string iface;
        // How many access points broadcast it.
        int accessPoints{1};
        bool operator==(const WifiNetwork&) const = default;
    };

    // "2.4 GHz", "5 GHz" or "6 GHz", and the channel, from a frequency in MHz; empty or 0 when unknown.
    inline std::string WifiBand(int frequency)
    {
        if (frequency >= 2400 && frequency < 2500)
        {
            return "2.4 GHz";
        }
        if (frequency >= 5150 && frequency < 5925)
        {
            return "5 GHz";
        }
        if (frequency >= 5925 && frequency <= 7125)
        {
            return "6 GHz";
        }
        return {};
    }

    inline int WifiChannel(int frequency)
    {
        if (frequency == 2484)
        {
            return 14;
        }
        if (frequency >= 2412 && frequency < 2484)
        {
            return (frequency - 2407) / 5;
        }
        if (frequency >= 5925 && frequency <= 7125)
        {
            return (frequency - 5950) / 5;
        }
        if (frequency >= 5150 && frequency < 5925)
        {
            return (frequency - 5000) / 5;
        }
        return 0;
    }

    struct WifiScan
    {
        // Strongest first.
        std::vector<WifiNetwork> networks;
        // Why there is nothing to show ("NetworkManager is not running"); empty when fine.
        std::string problem;
        bool operator==(const WifiScan&) const = default;
    };
}
