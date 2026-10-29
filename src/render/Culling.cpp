#include "Culling.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace Gibson
{
    Frustum FrustumFrom(const Mat4& viewProj)
    {
        // Gribb & Hartmann: each plane is the last row plus or minus another.
        const float* m = viewProj.m;
        auto row = [m](int r) { return std::array<float, 4>{m[r], m[4 + r], m[8 + r], m[12 + r]}; };
        const auto w = row(3);
        Frustum frustum{};
        for (int axis = 0; axis < 3; ++axis)
        {
            const auto r = row(axis);
            for (int k = 0; k < 4; ++k)
            {
                frustum.planes[axis * 2][k] = w[k] + r[k];
                frustum.planes[axis * 2 + 1][k] = w[k] - r[k];
            }
        }
        return frustum;
    }

    bool BoxVisible(const Frustum& frustum, Vec3 min, Vec3 max, Vec3 eye, float maxDistance)
    {
        for (const auto& p : frustum.planes)
        {
            // The corner furthest along the plane's normal.
            const float x = p[0] >= 0 ? max.x : min.x;
            const float y = p[1] >= 0 ? max.y : min.y;
            const float z = p[2] >= 0 ? max.z : min.z;
            if (p[0] * x + p[1] * y + p[2] * z + p[3] < 0)
            {
                return false;
            }
        }
        const float dx = std::max({min.x - eye.x, 0.0f, eye.x - max.x});
        const float dy = std::max({min.y - eye.y, 0.0f, eye.y - max.y});
        const float dz = std::max({min.z - eye.z, 0.0f, eye.z - max.z});
        return dx * dx + dy * dy + dz * dz <= maxDistance * maxDistance;
    }

    std::vector<std::pair<uint32_t, uint32_t>> VisibleRuns(const std::vector<InstanceRange>& ranges, const Frustum& frustum, Vec3 eye,
        float maxDistance, uint32_t total)
    {
        // Covered instances show only when a range holding them shows.
        std::vector<char> hidden(total, 0);
        std::vector<const InstanceRange*> shown;
        for (const InstanceRange& range : ranges)
        {
            if (range.first >= total)
            {
                continue;
            }
            if (BoxVisible(frustum, range.min, range.max, eye, maxDistance))
            {
                shown.push_back(&range);
                continue;
            }
            std::fill(hidden.begin() + range.first, hidden.begin() + std::min(total, range.first + range.count), 1);
        }
        for (const InstanceRange* range : shown)
        {
            std::fill(hidden.begin() + range->first, hidden.begin() + std::min(total, range->first + range->count), 0);
        }
        std::vector<std::pair<uint32_t, uint32_t>> runs;
        for (uint32_t i = 0; i < total;)
        {
            if (hidden[i])
            {
                ++i;
                continue;
            }
            uint32_t end = i;
            while (end < total && !hidden[end])
            {
                ++end;
            }
            runs.emplace_back(i, end - i);
            i = end;
        }
        return runs;
    }
}
