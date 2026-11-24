#include "NetworkFeeds.h"

#include "AppContext.h"
#include "DeviceInfo.h"
#include "DeviceRisk.h"
#include "FrameLoop.h"
#include "NeighbourScan.h"
#include "PortCheck.h"
#include "Sharing.h"
#include "WifiScan.h"
#include "Window.h"
#include "parts/NeighbourParts.h"
#include "probes/LinkProbe.h"
#include "sharing/ShareNotifier.h"

#include <glib.h>

#include <algorithm>
#include <map>
#include <set>

namespace Gibson
{
    namespace
    {
        constexpr int TableEverySeconds = 30;
        constexpr double SweepEverySeconds = 600;
        // The kernel's ARP answers come within this after the sweep.
        constexpr int AfterSweepSeconds = 3;
        constexpr int SweepPerSecond = 20;
        constexpr double NameKeptSeconds = 3600;
        constexpr double ForgottenAfterSeconds = 3600;
        constexpr int WifiEverySeconds = 30;
        constexpr int WifiScanEveryReads = 4;
        // How long a port has to answer Check This Device.
        constexpr int CheckTimeoutMs = 600;

        // A device's red flag follows its MAC across new addresses; else its address.
        std::string DeviceKey(const NetworkDevice& device)
        {
            return device.mac.empty() ? device.address : device.mac;
        }

        double WallNow()
        {
            return static_cast<double>(g_get_real_time()) / G_USEC_PER_SEC;
        }

        void Redraw(AppContext& app)
        {
            if (app.frames != nullptr)
            {
                app.frames->Ambient();
                app.frames->Invalidate();
            }
        }

        // What the devices thread keeps between passes.
        struct DeviceMemory
        {
            std::map<uint32_t, NetworkDevice> seen;
            std::map<uint32_t, double> namedAt;
            std::map<uint32_t, double> identifiedAt;
            std::map<std::string, std::string> vendors;
            std::set<std::string> askedVendors;
            double sweptAt{-SweepEverySeconds};
        };

        std::vector<NetworkDevice> Pass(DeviceMemory& memory, const FeedThread::Wait& wait, const FeedThread::Stopping& stopping, bool& go)
        {
            double now = WallNow();
            if (now - memory.sweptAt >= SweepEverySeconds)
            {
                memory.sweptAt = now;
                for (const Iface& iface : LocalInterfaces(false))
                {
                    if (ShowLink(iface.name))
                    {
                        SendDiscardProbes(SweepTargets(iface), SweepPerSecond, stopping);
                    }
                }
                if (!wait(AfterSweepSeconds))
                {
                    go = false;
                    return {};
                }
                now = WallNow();
            }
            const NeighbourTable table = ReadNeighbourTable();
            // The makers of prefixes not asked about yet, all at once (one read of the list).
            std::vector<std::string> prefixes;
            for (const NeighbourEntry& entry : table.entries)
            {
                const std::string prefix = MacPrefix(entry.mac);
                if (!IsLocallyAdministered(entry.mac) && memory.askedVendors.insert(prefix).second)
                {
                    prefixes.push_back(prefix);
                }
            }
            for (auto& [prefix, vendor] : LookUpVendors(prefixes))
            {
                memory.vendors[prefix] = std::move(vendor);
            }
            for (const NeighbourEntry& entry : table.entries)
            {
                if (stopping())
                {
                    go = false;
                    return {};
                }
                NetworkDevice& device = memory.seen[entry.address];
                device.address = FormatIpv4(entry.address);
                device.mac = entry.mac;
                device.iface = entry.iface;
                device.router = std::find(table.gateways.begin(), table.gateways.end(), entry.address) != table.gateways.end();
                device.lastSeen = now;
                if (IsLocallyAdministered(entry.mac))
                {
                    device.vendor = "private address";
                }
                else if (const auto vendor = memory.vendors.find(MacPrefix(entry.mac)); vendor != memory.vendors.end())
                {
                    device.vendor = vendor->second;
                }
                const auto named = memory.namedAt.find(entry.address);
                if (named == memory.namedAt.end() || now - named->second >= NameKeptSeconds)
                {
                    memory.namedAt[entry.address] = now;
                    device.name = LookUpName(entry.address);
                }
                // A TV or a cast device says what it is and runs, as it does to the Google Home app.
                const DeviceKind kind = KindOfDevice(device);
                const auto identified = memory.identifiedAt.find(entry.address);
                if ((kind == DeviceKind::Tv || kind == DeviceKind::Speaker) &&
                    (identified == memory.identifiedAt.end() || now - identified->second >= NameKeptSeconds))
                {
                    memory.identifiedAt[entry.address] = now;
                    const DeviceIdentity identity = LookUpIdentity(entry.address);
                    device.model = identity.model;
                    device.software = identity.software;
                    device.label = identity.label;
                }
            }
            std::erase_if(memory.seen, [&](const auto& item) { return now - item.second.lastSeen >= ForgottenAfterSeconds; });
            std::erase_if(memory.namedAt, [&](const auto& item) { return !memory.seen.contains(item.first); });
            std::erase_if(memory.identifiedAt, [&](const auto& item) { return !memory.seen.contains(item.first); });
            std::vector<NetworkDevice> devices;
            for (const auto& [address, device] : memory.seen)
            {
                devices.push_back(device);
            }
            // The router first, then by address (the map's order).
            std::stable_partition(devices.begin(), devices.end(), [](const NetworkDevice& device) { return device.router; });
            return devices;
        }
    }

    NetworkDevicesFeed::NetworkDevicesFeed(AppContext& app)
        : m_app{app}
    {
    }

    void NetworkDevicesFeed::SetOn(bool on)
    {
        if (on == m_thread.Running())
        {
            return;
        }
        if (!on)
        {
            m_thread.Stop();
            m_app.landscape.SetNetworkDevices({});
            Redraw(m_app);
            return;
        }
        m_thread.Start([this](const FeedThread::Wait& wait, const FeedThread::Stopping& stopping, const FeedThread::Deliver& deliver) {
            DeviceMemory memory;
            bool go = true;
            while (go)
            {
                std::vector<NetworkDevice> devices = Pass(memory, wait, stopping, go);
                if (!go)
                {
                    return;
                }
                deliver([this, devices = std::move(devices)]() mutable { Show(std::move(devices)); });
                go = wait(TableEverySeconds);
            }
        });
    }

    void FoldPeers(std::vector<NetworkDevice>& devices, const std::vector<PeerView>& peers)
    {
        std::set<std::string> addresses;
        std::set<std::string> names;
        for (const PeerView& peer : peers)
        {
            if (peer.self)
            {
                continue;
            }
            addresses.insert(peer.address);
            for (const PeerLink& link : peer.links)
            {
                if (!link.address.empty())
                {
                    addresses.insert(link.address);
                }
            }
            // An older Gibson does not tell its interfaces: its others answer to the same name.
            for (const NetworkDevice& device : devices)
            {
                if (device.address == peer.address && !device.name.empty())
                {
                    names.insert(device.name);
                }
            }
        }
        addresses.erase("");
        std::erase_if(devices, [&](const NetworkDevice& device) { return addresses.contains(device.address) || names.contains(device.name); });
    }

    void NetworkDevicesFeed::Show(std::vector<NetworkDevice> devices)
    {
        // The other Gibsons have islands of their own, with all their interfaces.
        if (m_app.sharing != nullptr)
        {
            FoldPeers(devices, m_app.sharing->Directory().All());
        }
        for (NetworkDevice& device : devices)
        {
            const auto flag = m_warnings.find(DeviceKey(device));
            device.warning = flag == m_warnings.end() ? std::string() : flag->second;
        }
        m_devices = devices;
        m_app.landscape.SetNetworkDevices(std::move(devices));
        Redraw(m_app);
    }

    void NetworkDevicesFeed::Check(const std::string& uri)
    {
        if (!uri.starts_with(DeviceUriScheme) || m_check.Running())
        {
            return;
        }
        const std::string address = uri.substr(std::string_view(DeviceUriScheme).size());
        const auto found = std::find_if(m_devices.begin(), m_devices.end(), [&](const NetworkDevice& d) { return d.address == address; });
        if (found == m_devices.end())
        {
            return;
        }
        const NetworkDevice device = *found;
        m_check.Start([this, device](const FeedThread::Wait&, const FeedThread::Stopping& stopping, const FeedThread::Deliver& deliver) {
            const std::vector<uint16_t> open = OpenTcpPorts(ParseIpv4(device.address), CheckedPorts(), CheckTimeoutMs, stopping);
            if (stopping())
            {
                return;
            }
            const DeviceAssessment assessment = AssessPorts(KindOfDevice(device), open);
            deliver([this, device, assessment] {
                m_check.Stop();
                if (assessment.red)
                {
                    m_warnings[DeviceKey(device)] = assessment.warning;
                }
                else
                {
                    m_warnings.erase(DeviceKey(device));
                }
                Show(m_devices);
                const std::string title =
                    (assessment.red ? "Red flags on " : "No red flags on ") + DeviceTitle(device);
                ShowAlert(m_app.window ? m_app.window->Gtk() : nullptr, title, DeviceReport(device, assessment), {"Close"}, nullptr, [](int) {});
            });
        });
    }

    WifiFeed::WifiFeed(AppContext& app)
        : m_app{app}
    {
    }

    void WifiFeed::SetOn(bool on)
    {
        if (on == m_thread.Running())
        {
            return;
        }
        if (!on)
        {
            m_thread.Stop();
            m_app.landscape.SetWifi({});
            Redraw(m_app);
            return;
        }
        m_thread.Start([this](const FeedThread::Wait& wait, const FeedThread::Stopping&, const FeedThread::Deliver& deliver) {
            int reads = 0;
            WifiScan last;
            bool first = true;
            do
            {
                WifiScan scan = ScanWifi(reads++ % WifiScanEveryReads == 0);
                if (first || scan != last)
                {
                    first = false;
                    last = scan;
                    deliver([this, scan = std::move(scan)]() mutable {
                        m_app.landscape.SetWifi(std::move(scan));
                        Redraw(m_app);
                    });
                }
            } while (wait(WifiEverySeconds));
        });
    }
}
