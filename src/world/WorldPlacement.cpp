#include "WorldPlacement.h"

#include "VecMath.h"

#include <algorithm>
#include <cmath>

namespace Gibson
{
    namespace
    {
        // Objects closer than this (center to center) overlap.
        constexpr float Spacing = 2.3f;
        // Rings of candidates are this far apart (in spacings), with this many steps per ring index.
        constexpr float RingGap = 0.75f;
        constexpr int StepsPerRing = 6;
        constexpr int MaxRings = 40;
        constexpr int MaxRingsOutside = 80;
        constexpr float FarAway = 1e30f;

        // Calls `visit(x, z)` for candidates on rings around (x, z), nearest first,
        // until it returns true.
        template <typename Visit>
        bool SearchRings(float x, float z, int rings, Visit visit)
        {
            for (int ring = 1; ring < rings; ++ring)
            {
                const float radius = ring * Spacing * RingGap;
                const int steps = StepsPerRing * ring;
                for (int step = 0; step < steps; ++step)
                {
                    const float angle = 2 * Pi * step / steps;
                    if (visit(x + std::cos(angle) * radius, z + std::sin(angle) * radius))
                    {
                        return true;
                    }
                }
            }
            return false;
        }
    }

    bool WorldPlacement::IsFree(float x, float z) const
    {
        return std::none_of(m_objects.begin(), m_objects.end(), [&](const WorldObject& object) { return std::hypot(object.x - x, object.z - z) < Spacing; });
    }

    std::pair<float, float> WorldPlacement::FreeSpot(float x, float z) const
    {
        if (IsFree(x, z))
        {
            return {x, z};
        }
        std::pair<float, float> found{x, z};
        SearchRings(x, z, MaxRings, [&](float px, float pz) {
            if (!IsFree(px, pz))
            {
                return false;
            }
            found = {px, pz};
            return true;
        });
        return found;
    }

    std::pair<float, float> WorldPlacement::Frontier() const
    {
        if (m_objects.empty())
        {
            return {0, 0};
        }
        float sumX = 0;
        float maxZ = -FarAway;
        for (const WorldObject& object : m_objects)
        {
            sumX += object.x;
            maxZ = std::max(maxZ, object.z);
        }
        return FreeSpot(sumX / static_cast<float>(m_objects.size()), maxZ + Spacing);
    }

    std::pair<float, float> WorldPlacement::FreeSpotOutside(float x, float z, float padMinX, float padMaxX, float padMinZ, float padMaxZ) const
    {
        auto outside = [&](float px, float pz) { return px < padMinX || px > padMaxX || pz < padMinZ || pz > padMaxZ; };
        if (outside(x, z))
        {
            const auto spot = FreeSpot(x, z);
            if (outside(spot.first, spot.second))
            {
                return spot;
            }
        }
        std::pair<float, float> found{};
        const bool ok = SearchRings(x, z, MaxRingsOutside, [&](float px, float pz) {
            if (!outside(px, pz))
            {
                return false;
            }
            const auto spot = FreeSpot(px, pz);
            if (!outside(spot.first, spot.second))
            {
                return false;
            }
            found = spot;
            return true;
        });
        return ok ? found : FreeSpot(x, z);
    }
}
