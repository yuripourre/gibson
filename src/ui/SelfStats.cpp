#include "SelfStats.h"

#include <algorithm>
#include <cmath>

namespace Gibson
{
    namespace
    {
        constexpr double Percent = 100.0;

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
        if (snapshot.vramTotal > 0)
        {
            stats.vramTotal = snapshot.vramTotal;
            stats.vramUsed = Stepped(snapshot.vramUsed, snapshot.vramTotal, FillStepPercent);
            stats.vramName = snapshot.vramName;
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
            sent.vramTotal != next.vramTotal || sent.vramName != next.vramName || sent.ports != next.ports)
        {
            return true;
        }
        if (std::abs(next.cpuPercent - sent.cpuPercent) >= CpuStepPercent * SendThresholdSteps ||
            Moved(sent.memUsed, next.memUsed, next.memTotal, FillStepPercent) ||
            Moved(sent.vramUsed, next.vramUsed, next.vramTotal, FillStepPercent))
        {
            return true;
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
            const ServiceSpec* service = services.ForPort(port.port);
            service = service != nullptr ? service : services.ForProcess(owner->second.process);
            service = service != nullptr ? service : services.ForUser(owner->second.user);
            if (service != nullptr || !owner->second.process.empty())
            {
                names.push_back({port.port, service != nullptr ? service->id : std::string{}, owner->second.process});
            }
        }
        return names;
    }
}
