#pragma once

#include "Nvml.h"
#include "Probe.h"
#include "VideoParsers.h"

#include <map>
#include <memory>

namespace Gibson
{
    // Every GPU's memory, the biggest first: mem_info on AMD and Intel discrete
    // (and an AMD integrated GPU's carve-out), NVML on NVIDIA (CUDA's memory is
    // never in fdinfo), or without NVML the PCI BAR plus fdinfo; each named from
    // pci.ids. Skips cards with no total (an Intel integrated GPU). On Windows:
    // DXGI for the cards, NVML or the GPU Adapter Memory counters for their use.
    class VideoProbe : public Probe
    {
    public:
        explicit VideoProbe(const HostFiles& files, std::unique_ptr<NvidiaMemory> nvidia = std::make_unique<NvidiaMemory>())
            : m_files{files}
            , m_nvidia{std::move(nvidia)}
        {
        }
        void Read(SystemSample& sample) override;

    private:
        // A card's model from pci.ids, read the first time the card is seen.
        std::string ModelOf(const std::string& device, const std::string& pdev);

        const HostFiles& m_files;
        std::unique_ptr<NvidiaMemory> m_nvidia;
        // By PCI device (0000:03:00.0): each card's own clients.
        std::map<std::string, FdinfoVram> m_fdinfo;
        std::map<std::string, std::string> m_models;
    };
}
