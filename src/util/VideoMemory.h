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
        // An integrated GPU with no memory of its own (Intel's): `used` is the RAM
        // its programs hold, out of half the system's RAM, the most Windows lets
        // such a GPU take ("shared GPU memory"). Kept after the cards with VRAM.
        bool shared{};
        bool operator==(const VideoMemory&) const = default;
    };

    // Cards with VRAM first, the biggest first, then shared memory: the order kept everywhere.
    inline bool BeforeInGpuOrder(const VideoMemory& a, const VideoMemory& b)
    {
        return a.shared != b.shared ? !a.shared : a.total > b.total;
    }

    // GPUs kept for one computer, the biggest first.
    inline constexpr size_t MaxGpus = 4;
}
