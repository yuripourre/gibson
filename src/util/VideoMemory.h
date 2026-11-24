#pragma once

// One GPU's memory, as the probes read it, the snapshot keeps it and peers
// send it: dedicated VRAM, or an integrated GPU's carve-out.

#include <cstddef>
#include <string>

namespace Gibson
{
    struct VideoMemory
    {
        // The card's model ("Radeon AI PRO R9700"), else its driver; may be empty.
        std::string name;
        double used{};
        double total{};
        bool operator==(const VideoMemory&) const = default;
    };

    // GPUs kept for one computer, the biggest first.
    inline constexpr size_t MaxGpus = 4;
}
