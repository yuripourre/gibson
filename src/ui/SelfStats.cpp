#include "SelfStats.h"

#include "OllamaStatus.h"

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

    void ApplyOllama(PeerStats& stats, const SystemSnapshot& snapshot, bool binaryInstalled)
    {
        stats.ollamaRunning = OllamaListening(snapshot);
        stats.ollamaInstalled = stats.ollamaRunning || binaryInstalled;
        stats.ollamaKnown = true;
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
            sent.vramTotal != next.vramTotal || sent.vramName != next.vramName || sent.ollamaKnown != next.ollamaKnown ||
            sent.ollamaInstalled != next.ollamaInstalled || sent.ollamaRunning != next.ollamaRunning)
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
}
