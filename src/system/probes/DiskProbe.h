#pragma once

#include "Probe.h"

namespace Gibson
{
    // Each mounted disk once (/proc/self/mounts), its size and use, and the
    // sectors moved per block device (/proc/diskstats).
    class DiskProbe : public Probe
    {
    public:
        static constexpr size_t MaxDisks = 6;

        explicit DiskProbe(const HostFiles& files)
            : m_files{files}
        {
        }
        void Read(SystemSample& sample) override;

    private:
        const HostFiles& m_files;
    };
}
