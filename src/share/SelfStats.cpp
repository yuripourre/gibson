#include "SelfStats.h"

#include "HostFiles.h"
#include "ShareService.h"

#include <glib.h>

#include <algorithm>
#include <cmath>

namespace Gibson
{
    namespace
    {
        constexpr double Percent = 100.0;
        constexpr double InstalledRecheckSeconds = 60.0;
        // A new address with no link change (a DHCP renewal) is noticed within this.
        constexpr double LinksRecheckSeconds = 60.0;

        // `value` rounded to a whole number of `steps` of `total`.
        double Stepped(double value, double total, int stepPercent)
        {
            if (total <= 0)
            {
                return 0;
            }
            const double step = total * stepPercent / Percent;
            return std::min(total, std::round(value / step) * step);
        }
    }

    PeerStats StatsFromSnapshot(const SystemSnapshot& snapshot)
    {
        PeerStats stats;
        stats.known = true;
        const double cpu = std::clamp(static_cast<double>(snapshot.cpu) * Percent, 0.0, Percent);
        stats.cpuPercent = static_cast<int>(std::round(cpu / CpuStepPercent)) * CpuStepPercent;
        stats.cores = static_cast<int>(snapshot.cores.size());
        stats.memTotal = snapshot.memTotal;
        stats.memUsed = Stepped(snapshot.memUsed, snapshot.memTotal, FillStepPercent);
        for (const VideoMemory& gpu : snapshot.gpus)
        {
            if (gpu.total > 0 && stats.gpus.size() < MaxGpus)
            {
                stats.gpus.push_back({gpu.name, Stepped(gpu.used, gpu.total, FillStepPercent), gpu.total, gpu.shared});
            }
        }
        for (const Disk& disk : snapshot.disks)
        {
            if (stats.disks.size() >= MaxPeerDisks)
            {
                break;
            }
            stats.disks.push_back({disk.path, Stepped(disk.used, disk.total, FillStepPercent), disk.total});
        }
        return stats;
    }

    void ApplyPorts(PeerStats& stats, const SystemSnapshot& snapshot, const std::vector<int>& installedPorts)
    {
        constexpr int MaxPort = 65535;
        stats.ports.clear();
        for (int port : snapshot.listening)
        {
            if (port > 0 && port <= MaxPort)
            {
                const bool open = std::find(snapshot.exposed.begin(), snapshot.exposed.end(), port) != snapshot.exposed.end();
                stats.ports.push_back({static_cast<uint16_t>(port), static_cast<uint8_t>(PortListening | (open ? PortExposed : 0))});
            }
        }
        for (int port : installedPorts)
        {
            if (port > 0 && port <= MaxPort)
            {
                stats.ports.push_back({static_cast<uint16_t>(port), PortInstalled});
            }
        }
        std::sort(stats.ports.begin(), stats.ports.end(), [](const PeerPort& a, const PeerPort& b) {
            return a.port != b.port ? a.port < b.port : (a.flags & PortListening) > (b.flags & PortListening);
        });
        // One entry per port: running wins over merely installed.
        stats.ports.erase(std::unique(stats.ports.begin(), stats.ports.end(), [](const PeerPort& a, const PeerPort& b) { return a.port == b.port; }),
            stats.ports.end());
        if (stats.ports.size() > MaxPeerPorts)
        {
            stats.ports.resize(MaxPeerPorts);
        }
    }

    namespace
    {
        bool Moved(double from, double to, double total, int stepPercent)
        {
            return total > 0 && std::abs(to - from) >= total * stepPercent * SendThresholdSteps / Percent;
        }
    }

    bool WorthSending(const PeerStats& sent, const PeerStats& next)
    {
        if (!sent.known || sent.cores != next.cores || sent.memTotal != next.memTotal || sent.disks.size() != next.disks.size() ||
            sent.gpus.size() != next.gpus.size() || sent.ports != next.ports)
        {
            return true;
        }
        if (std::abs(next.cpuPercent - sent.cpuPercent) >= CpuStepPercent * SendThresholdSteps ||
            Moved(sent.memUsed, next.memUsed, next.memTotal, FillStepPercent))
        {
            return true;
        }
        for (size_t i = 0; i < next.gpus.size(); ++i)
        {
            if (sent.gpus[i].name != next.gpus[i].name || sent.gpus[i].total != next.gpus[i].total || sent.gpus[i].shared != next.gpus[i].shared ||
                Moved(sent.gpus[i].used, next.gpus[i].used, next.gpus[i].total, FillStepPercent))
            {
                return true;
            }
        }
        for (size_t i = 0; i < next.disks.size(); ++i)
        {
            if (sent.disks[i].name != next.disks[i].name || sent.disks[i].total != next.disks[i].total ||
                Moved(sent.disks[i].used, next.disks[i].used, next.disks[i].total, FillStepPercent))
            {
                return true;
            }
        }
        return false;
    }

    int SteppedCpuTemp(int told, double celsius)
    {
        if (celsius <= 0)
        {
            return 0;
        }
        if (told > 0 && std::abs(celsius - told) < CpuTempStep)
        {
            return told;
        }
        const int stepped = static_cast<int>(std::lround(celsius / CpuTempStep)) * CpuTempStep;
        return std::clamp(stepped, CpuTempStep, MaxCpuCelsius);
    }

    std::vector<PeerPortName> PortNames(const PeerStats& stats, const SystemSnapshot& snapshot, const ServiceCatalog& services)
    {
        std::vector<PeerPortName> names;
        for (const PeerPort& port : stats.ports)
        {
            const auto owner = snapshot.listenerOwners.find(port.port);
            if ((port.flags & PortListening) == 0 || owner == snapshot.listenerOwners.end())
            {
                continue;
            }
            const ListenerOwner& ownerOf = owner->second;
            const ServiceSpec* service = services.ForListener(port.port, ownerOf.process, ownerOf.user, ownerOf.command);
            if (service != nullptr || !owner->second.process.empty())
            {
                names.push_back({port.port, service != nullptr ? service->id : std::string{}, owner->second.process});
            }
        }
        return names;
    }

    std::vector<PeerLink> LinksFromSnapshot(const SystemSnapshot& snapshot, const std::vector<Iface>& ifaces)
    {
        std::vector<PeerLink> links;
        for (const NetLink& link : snapshot.links)
        {
            if (links.size() >= MaxPeerLinks)
            {
                break;
            }
            const auto iface = std::find_if(ifaces.begin(), ifaces.end(), [&](const Iface& i) { return i.name == link.name; });
            links.push_back({link.name, iface == ifaces.end() ? std::string() : FormatIpv4(iface->address), link.vpn ? 'v' : link.wireless ? 'w' : 'e', link.up});
        }
        return links;
    }

    void SelfStatsFeed::Publish(ShareService& service, const SystemSnapshot& snapshot, const ServiceCatalog& services, bool shareLinks)
    {
        PeerStats next = StatsFromSnapshot(snapshot);
        if (service.BeingWatched())
        {
            const double now = static_cast<double>(g_get_monotonic_time()) / G_USEC_PER_SEC;
            if (m_installedCheckedAt <= 0 || now - m_installedCheckedAt >= InstalledRecheckSeconds)
            {
                HostFiles files;
                m_installedPorts = services.InstalledPorts(files);
                m_installedCheckedAt = now;
            }
        }
        ApplyPorts(next, snapshot, m_installedPorts);
        m_celsius = SteppedCpuTemp(m_celsius, snapshot.packageTemp);
        service.SetLocalCpuTemp(m_celsius);
        if (!shareLinks)
        {
            // Told once (an empty NETLINKS), so the islands drop what they showed.
            m_links.clear();
            m_linksReadAt = 0;
            service.SetLocalNetLinks({});
        }
        else
        {
            const double now = static_cast<double>(g_get_monotonic_time()) / G_USEC_PER_SEC;
            const auto same = [](const NetLink& a, const NetLink& b) { return a.name == b.name && a.up == b.up && a.vpn == b.vpn && a.wireless == b.wireless; };
            const bool changed = !std::equal(m_links.begin(), m_links.end(), snapshot.links.begin(), snapshot.links.end(), same);
            if (changed || m_linksReadAt <= 0 || now - m_linksReadAt >= LinksRecheckSeconds)
            {
                m_links = snapshot.links;
                m_linksReadAt = now;
                // Sent only when different from what was told (StatsExchange::SetNetLinks).
                service.SetLocalNetLinks(LinksFromSnapshot(snapshot, LocalInterfaces(false)));
            }
        }
        // Changes only when a listener comes or goes; sent only then.
        service.SetLocalPortNames(PortNames(next, snapshot, services));
        if (WorthSending(m_sent, next))
        {
            m_sent = next;
            service.SetLocalStats(std::move(next));
        }
    }
}
