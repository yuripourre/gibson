#pragma once

#include "LandParts.h"
#include "SystemMonitor.h"

#include <vector>

namespace Gibson
{
    // A wall section per disk, centered on the district at `z`: filled to
    // `fill` (quantized 0..1), warming past 70% and lit by `io`.
    void BuildWall(const District& district, float z, const std::vector<Disk>& disks, const std::vector<float>& fill,
        const std::vector<float>& io, bool dark, LandGeometry& out);
}
