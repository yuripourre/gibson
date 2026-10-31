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
        // Swap in use (0..1); no swap tank is drawn without swap.
        float swap{};
        // Processes killed for memory in the last hour.
        int killed{};
    };

    // Where the tank stands: beside the obelisk, on its right.
    Vec3 MemoryPlace(const District& district);

    // Where the swap tank stands: next to the memory tank.
    Vec3 SwapPlace(const District& district);

    // RAM and swap, each in a tank of its own filled to how much is in use,
    // calm until about 60%, then amber, red when nearly full. The RAM tank's
    // label shows the share in use, and a red line under it counts processes
    // killed for memory; its hover card holds the exact `snapshot` (use,
    // pressure, kills). The swap tank, drawn only when there is swap, has its
    // own label and card.
    void BuildMemory(const District& district, const MemoryState& state, const SystemSnapshot& snapshot, bool dark, LandGeometry& out);
}
