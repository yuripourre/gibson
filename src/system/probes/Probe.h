#pragma once

#include "HostFiles.h"
#include "Sample.h"

namespace Gibson
{
    // Reads one part of the machine into a sample. Probes run one at a time
    // on the sampler's thread and may keep what they learned between samples
    // (a sensor's path, container names).
    class Probe
    {
    public:
        virtual ~Probe() = default;
        virtual void Read(SystemSample& sample) = 0;
    };
}
