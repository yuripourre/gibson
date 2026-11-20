#pragma once

#include "Probe.h"
#include "VideoParsers.h"

namespace Gibson
{
    // Dedicated GPU VRAM: mem_info on AMD and Intel discrete, or the PCI BAR
    // plus fdinfo on NVIDIA. Skips cards with no total (integrated GPUs).
    class VideoProbe : public Probe
    {
    public:
        explicit VideoProbe(const HostFiles& files)
            : m_files{files}
        {
        }
        void Read(SystemSample& sample) override;

    private:
        const HostFiles& m_files;
        FdinfoVram m_fdinfo;
    };
}
