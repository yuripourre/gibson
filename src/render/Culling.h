#pragma once

#include "VecMath.h"

#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>

namespace Gibson
{
    // A run of instances in a buffer and the box they stay inside.
    struct InstanceRange
    {
        Vec3 min, max;
        uint32_t first;
        uint32_t count;
    };

    // The six planes of a view: a point is inside where
    // a·x + b·y + c·z + d >= 0 for every plane.
    struct Frustum
    {
        float planes[6][4];
    };

    Frustum FrustumFrom(const Mat4& viewProj);

    // Whether any of the box may show: inside the frustum, and with its
    // nearest point closer to `eye` than `maxDistance` (past it, the fog has
    // swallowed everything).
    bool BoxVisible(const Frustum& frustum, Vec3 min, Vec3 max, Vec3 eye, float maxDistance);

    // What to draw of `total` instances, as (first, count) runs in order:
    // the visible ranges, neighbours merged into one run. Instances no range
    // covers are always drawn, so a missing range never hides anything.
    std::vector<std::pair<uint32_t, uint32_t>> VisibleRuns(const std::vector<InstanceRange>& ranges, const Frustum& frustum, Vec3 eye,
        float maxDistance, uint32_t total);

    // The box around `count` boxes given by center-bottom `position` and
    // `scale` (as BlockInstance has them), grown by `margin` on every side.
    template <typename Blocks>
    InstanceRange RangeAround(const Blocks& blocks, uint32_t first, uint32_t count, float margin)
    {
        Vec3 lo{1e30f, 1e30f, 1e30f}, hi{-1e30f, -1e30f, -1e30f};
        for (uint32_t i = first; i < first + count; ++i)
        {
            const auto& b = blocks[i];
            lo = {std::min(lo.x, b.position[0] - b.scale[0] / 2), std::min(lo.y, b.position[1]), std::min(lo.z, b.position[2] - b.scale[2] / 2)};
            hi = {std::max(hi.x, b.position[0] + b.scale[0] / 2), std::max(hi.y, b.position[1] + b.scale[1]),
                std::max(hi.z, b.position[2] + b.scale[2] / 2)};
        }
        return {{lo.x - margin, lo.y - margin, lo.z - margin}, {hi.x + margin, hi.y + margin, hi.z + margin}, first, count};
    }
}
