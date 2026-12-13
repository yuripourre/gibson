#include "WebPeers.h"

#include "Json.h"

#include <cstdio>
#include <string>

namespace Gibson
{
    namespace
    {
        std::string Number(double value)
        {
            char text[64];
            std::snprintf(text, sizeof(text), "%.6g", value);
            return text;
        }

        std::string Bool(bool value)
        {
            return value ? "true" : "false";
        }

        std::string GpuJson(const WebPeerGpu& gpu)
        {
            return "{\"name\":" + JsonQuote(gpu.name) + ",\"used\":" + Number(gpu.used) + ",\"total\":" + Number(gpu.total) +
                ",\"shared\":" + Bool(gpu.shared) + "}";
        }

        std::string DiskJson(const WebPeerDisk& disk)
        {
            return "{\"name\":" + JsonQuote(disk.name) + ",\"used\":" + Number(disk.used) + ",\"total\":" + Number(disk.total) + "}";
        }

        std::string JobJson(const WebPeerJob& job)
        {
            std::string lines;
            for (const std::string& line : job.lines)
            {
                lines += (lines.empty() ? "" : ",") + JsonQuote(line);
            }
            std::string out = "{\"id\":" + JsonQuote(job.id) + ",\"label\":" + JsonQuote(job.label) + ",\"running\":" + Bool(job.running);
            out += ",\"progress\":" + (job.progress >= 0 ? Number(job.progress) : std::string("null"));
            out += ",\"message\":" + JsonQuote(job.message);
            out += ",\"elapsed\":" + Number(job.elapsed);
            out += ",\"worker\":" + JsonQuote(job.worker);
            out += ",\"gpu\":" + Bool(job.gpu);
            out += ",\"lines\":[" + lines + "]}";
            return out;
        }

        std::string WaitingJson(const WebPeerWaiting& waiting)
        {
            return "{\"id\":" + JsonQuote(waiting.id) + ",\"label\":" + JsonQuote(waiting.label) + ",\"gpu\":" + Bool(waiting.gpu) +
                ",\"core\":" + Bool(waiting.core) + "}";
        }

        int GpuUsed(const WebPeerInfo& peer)
        {
            int used = 0;
            for (const WebPeerJob& job : peer.jobs)
            {
                if (job.running && job.gpu)
                {
                    ++used;
                }
            }
            return used;
        }

        std::string PeerJson(const WebPeerInfo& peer)
        {
            std::string gpus;
            for (const WebPeerGpu& gpu : peer.gpus)
            {
                gpus += (gpus.empty() ? "" : ",") + GpuJson(gpu);
            }
            std::string disks;
            for (const WebPeerDisk& disk : peer.disks)
            {
                disks += (disks.empty() ? "" : ",") + DiskJson(disk);
            }
            std::string jobs;
            for (const WebPeerJob& job : peer.jobs)
            {
                jobs += (jobs.empty() ? "" : ",") + JobJson(job);
            }
            std::string waiting;
            for (const WebPeerWaiting& item : peer.waiting)
            {
                waiting += (waiting.empty() ? "" : ",") + WaitingJson(item);
            }
            std::string out = "{\"fingerprint\":" + JsonQuote(peer.fingerprint);
            out += ",\"name\":" + JsonQuote(peer.name);
            out += ",\"state\":" + JsonQuote(peer.state);
            out += ",\"self\":" + Bool(peer.self);
            out += ",\"statsKnown\":" + Bool(peer.statsKnown);
            out += ",\"cpu\":" + std::to_string(peer.cpuPercent);
            out += ",\"cores\":" + std::to_string(peer.cores);
            out += ",\"memUsed\":" + Number(peer.memUsed);
            out += ",\"memTotal\":" + Number(peer.memTotal);
            out += ",\"gpus\":[" + gpus + "]";
            out += ",\"disks\":[" + disks + "]";
            out += ",\"jobsLimit\":" + std::to_string(peer.jobsLimit);
            out += ",\"jobsRunning\":" + std::to_string(static_cast<int>(peer.jobs.size()));
            out += ",\"gpuSlots\":" + std::to_string(peer.gpuSlots);
            out += ",\"gpuUsed\":" + std::to_string(GpuUsed(peer));
            out += ",\"jobs\":[" + jobs + "]";
            out += ",\"waiting\":[" + waiting + "]}";
            return out;
        }
    }

    std::string WebPeersJson(const std::vector<WebPeerInfo>& peers)
    {
        std::string items;
        for (const WebPeerInfo& peer : peers)
        {
            items += (items.empty() ? "" : ",") + PeerJson(peer);
        }
        return "{\"peers\":[" + items + "]}";
    }
}
