#pragma once

#include "Probe.h"

namespace Gibson
{
    // How long tasks stalled waiting for memory, CPU and I/O (/proc/pressure).
    class PressureProbe : public Probe
    {
    public:
        explicit PressureProbe(const HostFiles& files)
            : m_files{files}
        {
        }
        void Read(SystemSample& sample) override;

    private:
        const HostFiles& m_files;
    };
}
