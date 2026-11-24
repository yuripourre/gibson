#pragma once

#include "HostFiles.h"

#include <cstdint>
#include <set>
#include <string>
#include <string_view>

namespace Gibson
{
    // A byte count from mem_info_vram_* (0 when missing or unreadable).
    uint64_t ParseVramBytes(std::string_view text);

    // The largest PCI memory window in a drm device `resource` file (bytes).
    uint64_t LargestPciBarBytes(std::string_view resource);

    // Sum of VRAM attributed to unique drm-client-id values on `pdev`
    // (for example 0000:01:00.0), from /proc/*/fdinfo/*.
    uint64_t SumFdinfoVramForPdev(const HostFiles& files, std::string_view pdev);

    // The same sum, kept between samples: it remembers which fdinfo files
    // are the GPU's, so a sample reads only those, plus the processes that
    // appeared since. A full scan every FullScanEvery samples finds fds that
    // existing processes opened later.
    class FdinfoVram
    {
    public:
        static constexpr unsigned FullScanEvery = 30;
        uint64_t Sum(const HostFiles& files, std::string_view pdev);

    private:
        unsigned m_sinceFull{};
        std::set<std::string> m_seen;
        std::set<std::string> m_clients;
    };

    // The model name from /proc/driver/nvidia/gpus/*/information, or empty.
    std::string NvidiaModelName(const HostFiles& files);

    // A PCI device's name in `pciIds` (the text of hwdata's pci.ids), looked up
    // under its vendor: the part in brackets when there is one ("Navi 48 [Radeon
    // AI PRO R9700]" is "Radeon AI PRO R9700"), else the whole name; empty when
    // not listed. `vendor` and `device` as sysfs writes them ("0x1002").
    std::string PciDeviceName(std::string_view pciIds, std::string_view vendor, std::string_view device);

    // Wire name for a STATS disk triple carrying VRAM.
    std::string VramStatsDiskName(std::string_view model);
    constexpr std::string_view VramStatsPrefix = "vram";

    // Whether a STATS disk name carries VRAM instead of a mount.
    bool IsVramStatsDiskName(std::string_view name);
    // The model part after the "vram " prefix; empty when the name is just "vram".
    std::string VramModelFromStatsDiskName(std::string_view name);

}
