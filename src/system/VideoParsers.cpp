#include "VideoParsers.h"

#include "Text.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <map>
#include <set>
#include <string>

namespace Gibson
{
    namespace
    {
        constexpr const char* NvidiaGpus = "/proc/driver/nvidia/gpus/";

        bool IsPid(std::string_view name)
        {
            return !name.empty() && std::all_of(name.begin(), name.end(), [](unsigned char c) { return std::isdigit(c) != 0; });
        }

        // "65536 KiB", "325 MiB", or a plain number of bytes, as the DRM fdinfo spec has it.
        uint64_t LineBytes(std::string_view line)
        {
            const auto words = Words(line);
            if (words.empty())
            {
                return 0;
            }
            const uint64_t value = ToNumber(words[0]);
            const std::string unit = words.size() > 1 ? words[1] : std::string();
            constexpr uint64_t Kibi = 1024;
            return unit == "KiB" ? value * Kibi : unit == "MiB" ? value * Kibi * Kibi : unit == "GiB" ? value * Kibi * Kibi * Kibi : value;
        }

        std::string FieldAfter(std::string_view text, std::string_view key)
        {
            const std::string prefix = std::string(key) + ":";
            for (const std::string& line : Lines(text))
            {
                if (line.starts_with(prefix))
                {
                    std::string value = line.substr(prefix.size());
                    while (!value.empty() && value.front() == '\t')
                    {
                        value.erase(value.begin());
                    }
                    return value;
                }
            }
            return {};
        }

        bool VramFdinfoLine(std::string_view key)
        {
            return key == "drm-memory-vram" || key == "drm-resident-vram";
        }

        // What an integrated GPU holds in RAM: i915's system region, xe's gtt.
        bool SystemFdinfoLine(std::string_view key)
        {
            return key.starts_with("drm-resident-system") || key.starts_with("drm-resident-gtt");
        }
    }

    uint64_t ParseVramBytes(std::string_view text)
    {
        return ToNumber(text);
    }

    uint64_t LargestPciBarBytes(std::string_view resource)
    {
        uint64_t largest = 0;
        for (const std::string& line : Lines(resource))
        {
            const auto words = Words(line);
            if (words.size() < 2)
            {
                continue;
            }
            char* end = nullptr;
            const uint64_t start = std::strtoull(words[0].c_str(), &end, 16);
            if (end == words[0].c_str())
            {
                continue;
            }
            end = nullptr;
            const uint64_t endAddr = std::strtoull(words[1].c_str(), &end, 16);
            if (end == words[1].c_str() || endAddr < start)
            {
                continue;
            }
            largest = std::max(largest, endAddr - start + 1);
        }
        return largest;
    }

    uint64_t SumFdinfoVramForPdev(const HostFiles& files, std::string_view pdev)
    {
        return FdinfoVram{}.Sum(files, pdev);
    }

    uint64_t FdinfoVram::Sum(const HostFiles& files, std::string_view pdev)
    {
        // Looking at every fd of every process is thousands of reads: do it
        // for processes not seen yet, and for all of them now and then.
        const bool full = m_sinceFull == 0;
        m_sinceFull = (m_sinceFull + 1) % FullScanEvery;
        if (full)
        {
            m_seen.clear();
            m_clients.clear();
        }
        std::set<std::string> present;
        for (const std::string& pid : files.List("/proc"))
        {
            if (!IsPid(pid))
            {
                continue;
            }
            present.insert(pid);
            if (m_seen.contains(pid))
            {
                continue;
            }
            m_seen.insert(pid);
            const std::string fdinfoDir = "/proc/" + pid + "/fdinfo";
            for (const std::string& fd : files.List(fdinfoDir))
            {
                const std::string path = fdinfoDir + "/" + fd;
                if (FieldAfter(files.Read(path), "drm-pdev") == pdev)
                {
                    m_clients.insert(path);
                }
            }
        }
        std::erase_if(m_seen, [&](const std::string& pid) { return !present.contains(pid); });

        std::map<std::string, uint64_t> perClient;
        for (auto it = m_clients.begin(); it != m_clients.end();)
        {
            const std::string text = files.Read(*it);
            if (text.empty() || FieldAfter(text, "drm-pdev") != pdev)
            {
                // The process or the fd is gone.
                it = m_clients.erase(it);
                continue;
            }
            uint64_t bytes = 0;
            for (const std::string& line : Lines(text))
            {
                const auto colon = line.find(':');
                const std::string key = colon == std::string::npos ? std::string() : line.substr(0, colon);
                if (colon == std::string::npos || !(m_region == FdinfoRegion::Vram ? VramFdinfoLine(key) : SystemFdinfoLine(key)))
                {
                    continue;
                }
                // VRAM: the biggest of what is said; RAM: its regions (system0, system1...) add up.
                const uint64_t value = LineBytes(line.substr(colon + 1));
                bytes = m_region == FdinfoRegion::Vram ? std::max(bytes, value) : bytes + value;
            }
            if (bytes > 0)
            {
                const std::string client = FieldAfter(text, "drm-client-id");
                const std::string key = client.empty() ? *it : client;
                perClient[key] = std::max(perClient[key], bytes);
            }
            ++it;
        }
        uint64_t total = 0;
        for (const auto& [client, bytes] : perClient)
        {
            (void)client;
            total += bytes;
        }
        return total;
    }

    std::string NvidiaModelName(const HostFiles& files)
    {
        for (const std::string& gpu : files.List(NvidiaGpus))
        {
            const std::string info = files.Read(NvidiaGpus + gpu + "/information");
            for (const std::string& line : Lines(info))
            {
                constexpr std::string_view prefix = "Model:";
                if (line.starts_with(prefix))
                {
                    std::string model = line.substr(prefix.size());
                    while (!model.empty() && (model.front() == ' ' || model.front() == '\t'))
                    {
                        model.erase(model.begin());
                    }
                    return model;
                }
            }
        }
        return {};
    }

    uint64_t MemTotalBytes(std::string_view meminfo)
    {
        for (const std::string& line : Lines(meminfo))
        {
            if (line.starts_with("MemTotal:"))
            {
                const auto words = Words(line.substr(9));
                return words.empty() ? 0 : ToNumber(words[0]) * 1024;
            }
        }
        return 0;
    }

    std::string PciDeviceName(std::string_view pciIds, std::string_view vendor, std::string_view device)
    {
        // "0x1002\n" to "1002".
        auto id = [](std::string_view text) {
            while (!text.empty() && (text.back() == '\n' || text.back() == ' '))
            {
                text.remove_suffix(1);
            }
            if (text.starts_with("0x") || text.starts_with("0X"))
            {
                text.remove_prefix(2);
            }
            std::string out(text);
            for (char& c : out)
            {
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            }
            return out;
        };
        const std::string vendorId = id(vendor);
        const std::string deviceId = id(device);
        if (vendorId.size() != 4 || deviceId.size() != 4)
        {
            return {};
        }
        bool inVendor = false;
        size_t start = 0;
        while (start < pciIds.size())
        {
            size_t end = pciIds.find('\n', start);
            if (end == std::string_view::npos)
            {
                end = pciIds.size();
            }
            const std::string_view line = pciIds.substr(start, end - start);
            start = end + 1;
            if (line.empty() || line[0] == '#')
            {
                continue;
            }
            if (line[0] != '\t')
            {
                // A vendor line ("1002  Advanced Micro Devices..."); past ours, it is not listed.
                if (inVendor)
                {
                    return {};
                }
                inVendor = line.starts_with(vendorId) && line.size() > 4 && line[4] == ' ';
                continue;
            }
            // "\t7551  Navi 48 [Radeon AI PRO R9700]"; subsystems ("\t\t...") are skipped.
            if (!inVendor || line.size() < 7 || line[1] == '\t' || line.substr(1, 4) != deviceId)
            {
                continue;
            }
            std::string_view name = line.substr(5);
            while (!name.empty() && name.front() == ' ')
            {
                name.remove_prefix(1);
            }
            const size_t open = name.rfind('[');
            const size_t close = name.rfind(']');
            if (open != std::string_view::npos && close != std::string_view::npos && close > open + 1)
            {
                return std::string(name.substr(open + 1, close - open - 1));
            }
            return std::string(name);
        }
        return {};
    }

    namespace
    {
        constexpr std::string_view SharedWord = "shared";
    }

    std::string VramStatsDiskName(std::string_view model, bool shared)
    {
        std::string name(VramStatsPrefix);
        if (shared)
        {
            name += " " + std::string(SharedWord);
        }
        if (!model.empty())
        {
            name += " " + std::string(model);
        }
        return name;
    }

    bool IsSharedVramStatsDiskName(std::string_view name)
    {
        const std::string prefix = std::string(VramStatsPrefix) + " " + std::string(SharedWord);
        return name == prefix || name.starts_with(prefix + " ");
    }

    bool IsVramStatsDiskName(std::string_view name)
    {
        return name == VramStatsPrefix || name.starts_with(std::string(VramStatsPrefix) + " ");
    }

    std::string VramModelFromStatsDiskName(std::string_view name)
    {
        if (name == VramStatsPrefix)
        {
            return {};
        }
        constexpr std::string_view prefix = "vram ";
        if (IsSharedVramStatsDiskName(name))
        {
            const size_t skip = prefix.size() + SharedWord.size() + 1;
            return name.size() > skip ? std::string(name.substr(skip)) : std::string();
        }
        if (name.starts_with(prefix))
        {
            return std::string(name.substr(prefix.size()));
        }
        return {};
    }
}
