#include "VideoProbe.h"

#include "VideoParsers.h"

#include <algorithm>
#include <cctype>
#include <optional>

#include <string>

namespace Gibson
{
    namespace
    {
        constexpr const char* DrmClass = "/sys/class/drm/";

        bool IsDrmCard(std::string_view name)
        {
            if (!name.starts_with("card") || name.size() <= 4)
            {
                return false;
            }
            for (size_t i = 4; i < name.size(); ++i)
            {
                if (std::isdigit(static_cast<unsigned char>(name[i])) == 0)
                {
                    return false;
                }
            }
            return true;
        }

        std::string Basename(const std::string& path)
        {
            const size_t slash = path.find_last_of('/');
            return slash == std::string::npos ? path : path.substr(slash + 1);
        }

        struct CardVram
        {
            double total{};
            double used{};
            std::string name;
        };

        CardVram ReadCard(const HostFiles& files, NvidiaMemory& nvidia, FdinfoVram& fdinfo, const std::string& cardName)
        {
            CardVram card;
            const std::string cardPath = DrmClass + cardName;
            const std::string device = files.Resolve(cardPath + "/device");
            if (device.empty() || !files.Exists(device))
            {
                return card;
            }
            const std::string driverLink = files.Link(device + "/driver");
            const std::string driver = driverLink.empty() ? std::string{} : Basename(files.Resolve(driverLink));
            const std::string pdev = Basename(device);
            const std::string totalPath = device + "/mem_info_vram_total";
            const std::string usedPath = device + "/mem_info_vram_used";
            if (files.Exists(totalPath))
            {
                const uint64_t total = ParseVramBytes(files.Read(totalPath));
                if (total == 0)
                {
                    return card;
                }
                card.total = static_cast<double>(total);
                card.used = static_cast<double>(std::min(ParseVramBytes(files.Read(usedPath)), total));
                card.name = driver.empty() ? "GPU" : driver;
                return card;
            }
            if (driver != "nvidia")
            {
                return card;
            }
            if (const std::optional<GpuMemory> memory = nvidia.Card(pdev))
            {
                card.total = memory->total;
                card.used = memory->used;
                card.name = memory->name;
                return card;
            }
            // No NVML: the BAR is the card's memory only with Resizable BAR,
            // and fdinfo holds what is drawn, not what CUDA has.
            const uint64_t bar = LargestPciBarBytes(files.Read(device + "/resource"));
            if (bar == 0)
            {
                return card;
            }
            card.total = static_cast<double>(bar);
            card.used = static_cast<double>(std::min(fdinfo.Sum(files, pdev), bar));
            const std::string model = NvidiaModelName(files);
            card.name = model.empty() ? "NVIDIA" : model;
            return card;
        }
    }

#ifndef _WIN32
    void VideoProbe::Read(SystemSample& sample)
    {
        sample.vramTotal = 0;
        sample.vramUsed = 0;
        sample.vramName.clear();
        CardVram best;
        for (const std::string& name : m_files.List(DrmClass))
        {
            if (!IsDrmCard(name))
            {
                continue;
            }
            const CardVram card = ReadCard(m_files, *m_nvidia, m_fdinfo, name);
            if (card.total > best.total)
            {
                best = card;
            }
        }
        if (best.total <= 0)
        {
            return;
        }
        sample.vramTotal = best.total;
        sample.vramUsed = best.used;
        sample.vramName = best.name;
    }
#endif
}
