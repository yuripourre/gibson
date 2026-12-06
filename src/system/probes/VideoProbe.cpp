#include "VideoProbe.h"

#include "VideoParsers.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <optional>
#include <set>
#include <string>

namespace Gibson
{
    namespace
    {
        constexpr const char* DrmClass = "/sys/class/drm/";
        // hwdata's list of PCI ids, for the cards' names.
        constexpr std::array<const char*, 2> PciIdsFiles{"/usr/share/hwdata/pci.ids", "/usr/share/misc/pci.ids"};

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

        // `device` is the card's resolved sysfs device folder.
        VideoMemory ReadCard(const HostFiles& files, NvidiaMemory& nvidia, std::map<std::string, FdinfoVram>& fdinfos, const std::string& device,
            const std::string& model, bool& integrated)
        {
            VideoMemory card;
            integrated = false;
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
                // amdgpu names the maker of a card's memory chips (mem_info_vram_vendor) only where there are
                // some; a processor's integrated graphics has a carve-out of system RAM, and no such file.
                integrated = driver == "amdgpu" && !files.Exists(device + "/mem_info_vram_vendor");
                card.name = !model.empty() ? model : driver.empty() ? "GPU" : driver;
                return card;
            }
            if (driver == "i915" || driver == "xe")
            {
                // Intel's integrated GPU has no VRAM: what its programs hold in RAM,
                // out of half of it, the most Windows lets it take.
                const uint64_t ram = MemTotalBytes(files.Read("/proc/meminfo"));
                if (ram == 0)
                {
                    return card;
                }
                card.total = static_cast<double>(ram / 2);
                FdinfoVram& system = fdinfos.try_emplace(pdev + " system", FdinfoRegion::System).first->second;
                card.used = std::min(static_cast<double>(system.Sum(files, pdev)), card.total);
                card.name = !model.empty() ? model : "Intel";
                card.shared = true;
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
            card.used = static_cast<double>(std::min(fdinfos[pdev].Sum(files, pdev), bar));
            const std::string nvidiaModel = NvidiaModelName(files);
            card.name = !model.empty() ? model : nvidiaModel.empty() ? "NVIDIA" : nvidiaModel;
            return card;
        }
    }

#ifndef _WIN32
    std::string VideoProbe::ModelOf(const std::string& device, const std::string& pdev)
    {
        const auto known = m_models.find(pdev);
        if (known != m_models.end())
        {
            return known->second;
        }
        std::string model;
        const std::string vendor = m_files.Read(device + "/vendor");
        const std::string id = m_files.Read(device + "/device");
        for (const char* file : PciIdsFiles)
        {
            if (m_files.Exists(file))
            {
                model = PciDeviceName(m_files.Read(file), vendor, id);
                break;
            }
        }
        m_models[pdev] = model;
        return model;
    }

    void VideoProbe::Read(SystemSample& sample)
    {
        sample.gpus.clear();
        std::set<std::string> seen;
        std::vector<VideoMemory> processorGraphics;
        for (const std::string& name : m_files.List(DrmClass))
        {
            if (!IsDrmCard(name))
            {
                continue;
            }
            const std::string device = m_files.Resolve(DrmClass + name + "/device");
            if (device.empty() || !m_files.Exists(device) || !seen.insert(device).second)
            {
                continue;
            }
            bool integrated = false;
            VideoMemory card = ReadCard(m_files, *m_nvidia, m_fdinfo, device, ModelOf(device, Basename(device)), integrated);
            if (card.total > 0)
            {
                (integrated ? processorGraphics : sample.gpus).push_back(std::move(card));
            }
        }
        // The processor's own graphics is not counted beside a card of its own; alone, it is the
        // computer's graphics (a Strix Halo with no other GPU) and stays.
        if (sample.gpus.empty())
        {
            sample.gpus = std::move(processorGraphics);
        }
        // Cards with VRAM, the biggest first (a dedicated card before an integrated
        // one's carve-out), then shared memory.
        std::stable_sort(sample.gpus.begin(), sample.gpus.end(), BeforeInGpuOrder);
        if (sample.gpus.size() > MaxGpus)
        {
            sample.gpus.resize(MaxGpus);
        }
    }
#endif
}
