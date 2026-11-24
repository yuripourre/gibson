#pragma once

#include "LandParts.h"
#include "SystemMonitor.h"

#include <vector>

namespace Gibson
{
    // Each GPU's fill (0..1), in the snapshot's order.
    struct VideoState
    {
        std::vector<float> used;
    };

    // Where GPU `gpu`'s tank stands (0: the biggest).
    Vec3 VideoPlace(const District& district, bool hasSwap, size_t gpu = 0);

    void BuildVideo(const District& district, const VideoState& state, const SystemSnapshot& snapshot, bool dark, LandGeometry& out);
}
