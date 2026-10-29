#pragma once

#include "Probe.h"

namespace Gibson
{
    // Memory and swap (/proc/meminfo), and processes killed for memory (/proc/vmstat).
    class MemoryProbe : public Probe
    {
    public:
        explicit MemoryProbe(const HostFiles& files)
            : m_files{files}
        {
        }
        void Read(SystemSample& sample) override;

    private:
        const HostFiles& m_files;
    };
}
