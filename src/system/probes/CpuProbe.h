#pragma once

#include "Probe.h"

namespace Gibson
{
    // Busy and total time, overall and per core (/proc/stat).
    class CpuProbe : public Probe
    {
    public:
        explicit CpuProbe(const HostFiles& files)
            : m_files{files}
        {
        }
        void Read(SystemSample& sample) override;

    private:
        const HostFiles& m_files;
    };
}
