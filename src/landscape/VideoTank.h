#pragma once

#include "LandParts.h"
#include "SystemMonitor.h"

namespace Gibson
{
    struct VideoState
    {
        float used{};
    };

    Vec3 VideoPlace(const District& district, bool hasSwap);

    void BuildVideo(const District& district, const VideoState& state, const SystemSnapshot& snapshot, bool dark, LandGeometry& out);
}
