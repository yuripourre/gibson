#pragma once

#include "LandParts.h"
#include "SystemMonitor.h"

#include <vector>

namespace Gibson
{
    // A wall section per disk, centered on the district, a little in front of `z` (the river's near edge): filled to
    // `fill` (quantized 0..1), warming past 70% and lit by `io`. The frames
    // redden with the I/O `stall` level (StallLevel of the exact share
    // `stalled`).
    void BuildWall(const District& district, float z, const std::vector<Disk>& disks, const std::vector<float>& fill,
        const std::vector<float>& io, float stall, double stalled, bool dark, LandGeometry& out);
}
