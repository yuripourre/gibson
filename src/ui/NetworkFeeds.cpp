#include "NetworkFeeds.h"

#include "AppContext.h"
#include "FrameLoop.h"
#include "NeighbourScan.h"
#include "Sharing.h"
#include "WifiScan.h"
#include "probes/LinkProbe.h"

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
            }
            std::erase_if(memory.seen, [&](const auto& item) { return now - item.second.lastSeen >= ForgottenAfterSeconds; });
            std::erase_if(memory.namedAt, [&](const auto& item) { return !memory.seen.contains(item.first); });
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
                deliver([this, devices = std::move(devices)]() mutable {
                    // The other Gibsons have islands of their own.
                    if (m_app.sharing != nullptr)
                    {
                        for (const PeerView& peer : m_app.sharing->Directory().All())
                        {
                            std::erase_if(devices, [&](const NetworkDevice& device) { return !peer.self && device.address == peer.address; });
                        }
                    }
                    m_app.landscape.SetNetworkDevices(std::move(devices));
                    Redraw(m_app);
                });
                go = wait(TableEverySeconds);
            }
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
