#pragma once

#include "LandParts.h"
#include "SystemMonitor.h"

#include <string>
#include <vector>

namespace Gibson
{
    // "full in ~5 hours", "full in ~12 days"; empty when not filling.
    std::string FullInText(double seconds);

    // A wall section per disk, centered on the district, a little in front of `z` (the river's near edge): filled to
    // `fill` (quantized 0..1), warming past 70% and lit by `io`. The frames
    // redden with the I/O `stall` level (StallLevel of the exact share
    // `stalled`), and a disk filling within a month says when it will be full.
    void BuildWall(const District& district, float z, const std::vector<Disk>& disks, const std::vector<float>& fill,
        const std::vector<float>& io, float stall, double stalled, bool dark, LandGeometry& out);
}
