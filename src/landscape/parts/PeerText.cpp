#include "PeerText.h"

#include "Format.h"

#include <algorithm>

namespace Gibson
{
    namespace
    {
        std::string Ago(double seconds)
        {
            return FormatDuration(std::max(0.0, seconds)) + " ago";
        }

        // " · 2 more waiting": the detached jobs in line behind this one.
        std::string WaitingText(const PeerGenJob& job)
        {
            return job.queued > 0 ? " · " + std::to_string(job.queued) + " more waiting" : std::string();
        }

        // "running 10m, about 30m left": linear from what is done so far.
        std::string RunningText(const PeerGenJob& job)
        {
            std::string text = "running " + FormatDuration(job.elapsed);
            if (job.progress > 0 && job.progress < 1)
            {
                text += ", about " + FormatDuration(job.elapsed * (1 - job.progress) / job.progress) + " left";
            }
            return text;
        }
    }

    std::string SendingText(const PeerView& peer)
    {
        if (peer.filesTotal <= 0)
        {
            return "Sending";
        }
        const int now = std::min(peer.filesDone + 1, peer.filesTotal);
        return "Sending " + std::to_string(now) + " of " + std::to_string(peer.filesTotal);
    }

    std::string GeneratingText(const PeerView& peer)
    {
        if (!peer.gen.running)
        {
            return {};
        }
        std::string text = "Generating";
        if (peer.gen.progress >= 0)
        {
            text += " " + std::to_string(static_cast<int>(peer.gen.progress * PercentScale)) + "%";
        }
        return text;
    }

    std::string PeerStateText(const PeerView& peer)
    {
        if (peer.self)
        {
            return "This computer";
        }
        switch (peer.state)
        {
        case PeerState::Unpaired:
            return "Not paired";
        case PeerState::Looking:
            return "Connecting";
        case PeerState::Online:
            return "Online";
        case PeerState::Asleep:
            return "Asleep";
        case PeerState::Off:
            return "(turned off)";
        case PeerState::Unreachable:
            return "(not reachable)";
        case PeerState::Firewalled:
            return "(blocked by a firewall)";
        }
        return {};
    }

    std::string PeerDetail(const PeerView& peer, double now)
    {
        std::string text = PeerStateText(peer);
        if (!peer.self && !Reachable(peer) && peer.lastSeen > 0)
        {
            text += " · last seen " + Ago(now - peer.lastSeen);
        }
        if (peer.paired && !peer.self && !peer.address.empty())
        {
            text += "\n" + peer.address;
        }
        if (!peer.paired && !peer.self)
        {
            return text + "\nDouble-click to pair and browse its shared folder";
        }
        if (Reachable(peer) && peer.stats.known)
        {
            const PeerStats& stats = peer.stats;
            text += "\nCPU " + std::to_string(stats.cpuPercent) + "%";
            if (stats.cores > 0)
            {
                text += " of " + std::to_string(stats.cores) + " cores";
            }
            text += "\nMemory " + FormatSize(stats.memUsed) + " of " + FormatSize(stats.memTotal);
            if (stats.vramTotal > 0)
            {
                text += "\nVideo " + FormatSize(stats.vramUsed) + " of " + FormatSize(stats.vramTotal);
                if (!stats.vramName.empty())
                {
                    text += " · " + stats.vramName;
                }
            }
            for (const PeerDisk& disk : stats.disks)
            {
                text += "\n" + disk.name + " " + FormatSize(disk.used) + " of " + FormatSize(disk.total);
            }
        }
        if (peer.gen.running)
        {
            text += "\n" + GeneratingText(peer) + " · " + peer.gen.label + " · " + RunningText(peer.gen) + WaitingText(peer.gen);
            if (!peer.gen.message.empty())
            {
                text += "\n" + peer.gen.message;
            }
        }
        if (Reachable(peer))
        {
            text += "\nDouble-click to browse, drop files here to send them";
        }
        if (peer.progress >= 0)
        {
            text += "\n" + SendingText(peer) + " · " + std::to_string(static_cast<int>(peer.progress * PercentScale)) + "%";
            if (!peer.progressNote.empty())
            {
                text += "\n" + peer.progressNote;
            }
            if (peer.queued > 0)
            {
                text += "\nWaiting:";
                for (const std::string& name : peer.waiting)
                {
                    text += " " + name + ";";
                }
                const int more = peer.queued - static_cast<int>(peer.waiting.size());
                text += more > 0 ? " and " + std::to_string(more) + " more drops" : std::string();
            }
        }
        return text;
    }

    std::string WorkerDetail(const PeerView& peer, const PeerWorker& worker, bool busy, double now)
    {
        std::string text;
        if (!Reachable(peer))
        {
            text = PeerStateText(peer);
            if (peer.lastSeen > 0)
            {
                text += " · last seen " + Ago(now - peer.lastSeen);
            }
        }
        else if (busy)
        {
            text = "Working";
            if (peer.gen.progress >= 0)
            {
                text += " " + std::to_string(static_cast<int>(peer.gen.progress * PercentScale)) + "%";
            }
            text += " on " + peer.gen.label + " · " + RunningText(peer.gen) + WaitingText(peer.gen);
            if (!peer.gen.message.empty())
            {
                text += "\n" + peer.gen.message;
            }
            for (const std::string& line : peer.gen.lines)
            {
                text += "\n  " + line;
            }
        }
        else if (worker.ready)
        {
            text = peer.gen.running ? "Waiting: " + peer.name + " runs one job at a time" : "Ready";
        }
        else
        {
            text = "Not ready" + (worker.reason.empty() ? std::string() : ": " + worker.reason);
        }
        if (!worker.kinds.empty())
        {
            text += "\nMakes: " + worker.kinds;
        }
        return text + "\nRight-click for more";
    }
}
