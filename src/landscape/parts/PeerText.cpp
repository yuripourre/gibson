#include "PeerText.h"

#include "Format.h"
#include "Station.h"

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

        std::string Percent(float progress)
        {
            return std::to_string(static_cast<int>(progress * PercentScale)) + "%";
        }

        // One of several jobs: "lifter-v3 42% · running 10m, about 13m left", its message under it.
        std::string JobLine(const PeerGenJob& job, const char* indent)
        {
            std::string text = std::string("\n") + indent + job.label + (job.progress >= 0 ? " " + Percent(job.progress) : std::string()) + " · " + RunningText(job);
            if (!job.message.empty())
            {
                text += std::string("\n") + indent + "  " + job.message;
            }
            return text;
        }
    }

    float GeneratingProgress(const PeerView& peer)
    {
        float sum = 0;
        int counted = 0;
        for (const PeerGenJob* job : RunningGenJobs(peer))
        {
            if (job->progress >= 0)
            {
                sum += std::clamp(job->progress, 0.0f, 1.0f);
                ++counted;
            }
        }
        return counted > 0 ? sum / static_cast<float>(counted) : -1.0f;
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
        if (!peer.otherGen.empty())
        {
            return "Generating " + std::to_string(peer.otherGen.size() + 1) + " jobs";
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
        case PeerState::CannotConnect:
            return "(heard, but ssh cannot log in)";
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
            for (size_t i = 0; i < stats.gpus.size(); ++i)
            {
                const VideoMemory& gpu = stats.gpus[i];
                text += "\n" + VideoTitle(stats.gpus, i) + " " + FormatSize(gpu.used) + " of " + FormatSize(gpu.total) + (gpu.shared ? " shared" : "");
            }
            for (const PeerDisk& disk : stats.disks)
            {
                text += "\n" + disk.name + " " + FormatSize(disk.used) + " of " + FormatSize(disk.total);
            }
        }
        if (peer.gen.running && peer.otherGen.empty())
        {
            text += "\n" + GeneratingText(peer) + " · " + peer.gen.label + " · " + RunningText(peer.gen) + WaitingText(peer.gen);
            if (!peer.gen.message.empty())
            {
                text += "\n" + peer.gen.message;
            }
        }
        else if (peer.gen.running)
        {
            text += "\n" + GeneratingText(peer) + WaitingText(peer.gen);
            for (const PeerGenJob* job : RunningGenJobs(peer))
            {
                text += JobLine(*job, "  ");
            }
        }
        if (Reachable(peer))
        {
            text += "\nDouble-click to browse, drop files here to send them";
        }
        if (PeerUpdating(peer))
        {
            text += peer.updateSending ? "\nSending a new Gibson there; it may then ask to build it" : "\nBuilding a new Gibson; it restarts when done";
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

    std::string WorkerDetail(const PeerView& peer, const PeerWorker* worker, const PeerGenJob* job, double now)
    {
        std::string text;
        const size_t running = RunningGenJobs(peer).size();
        const int limit = std::max(1, peer.gen.limit);
        // Jobs wait and there is no room for them now.
        const std::string full =
            "Waiting: " + peer.name + " runs " + (limit == 1 ? std::string("one job") : std::to_string(limit) + " jobs") + " at a time";
        if (!Reachable(peer))
        {
            text = PeerStateText(peer);
            if (peer.lastSeen > 0)
            {
                text += " · last seen " + Ago(now - peer.lastSeen);
            }
        }
        else if (job != nullptr)
        {
            text = "Working";
            if (job->progress >= 0)
            {
                text += " " + Percent(job->progress);
            }
            text += " on " + job->label + " · " + RunningText(*job) + WaitingText(peer.gen);
            if (!job->message.empty())
            {
                text += "\n" + job->message;
            }
            for (const std::string& line : job->lines)
            {
                text += "\n  " + line;
            }
            if (peer.gen.queued > 0 && running >= static_cast<size_t>(limit))
            {
                text += "\n" + full;
            }
        }
        else if (worker == nullptr || worker->ready)
        {
            // A free slot: any job may land here.
            text = "Ready for a job";
            if (peer.gen.queued > 0)
            {
                text += " · " + std::to_string(peer.gen.queued) + " waiting for what they need";
            }
        }
        else
        {
            text = "Not ready" + (worker->reason.empty() ? std::string() : ": " + worker->reason);
        }
        if (job != nullptr && worker != nullptr && !worker->kinds.empty())
        {
            text += "\nMakes: " + worker->kinds;
        }
        else if (job == nullptr && !peer.workers.empty())
        {
            text += "\nWorkers:";
            for (const PeerWorker& each : peer.workers)
            {
                text += " " + each.name + (each.ready ? "" : " (not ready)") + (&each == &peer.workers.back() ? "" : ",");
            }
        }
        return text + "\nRight-click for more";
    }
}
