#pragma once

#include "LandParts.h"
#include "SystemMonitor.h"

namespace Gibson
{
    // What the memory tank shows, quantized so that jitter never redraws.
    struct MemoryState
    {
        // Memory in use (0..1).
        float used{};
        // Processes killed for memory in the last hour.
        int killed{};
    };

    // Where the tank stands: beside the obelisk, on its right.
    Vec3 MemoryPlace(const District& district);

    // Memory on its own: a tank filled to how much is in use, calm until
    // about 60%, then amber, red when nearly full. Its label shows the share in use, and a
    // red line under it counts processes killed for memory; the hover card
    // holds the exact `snapshot` (use, swap, pressure, kills).
    void BuildMemory(const District& district, const MemoryState& state, const SystemSnapshot& snapshot, bool dark, LandGeometry& out);
}
