#pragma once

#include "Nvml.h"
#include "Probe.h"
#include "VideoParsers.h"

#include <memory>

namespace Gibson
{
    // Dedicated GPU VRAM: mem_info on AMD and Intel discrete, NVML on NVIDIA
    // (CUDA's memory is never in fdinfo), or without NVML the PCI BAR plus
    // fdinfo. Skips cards with no total (integrated GPUs). On Windows: DXGI
    // for the cards, NVML or the GPU Adapter Memory counters for their use.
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
        const HostFiles& m_files;
        std::unique_ptr<NvidiaMemory> m_nvidia;
        FdinfoVram m_fdinfo;
    };
}
