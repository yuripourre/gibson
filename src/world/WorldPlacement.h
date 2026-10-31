#pragma once

// Where things go: free spots among the placed objects, found by looking
// outward on rings of candidates. Pure; it only reads positions.

#include "WorldObject.h"

#include <utility>
#include <vector>

namespace Gibson
{
    class WorldPlacement
    {
    public:
        explicit WorldPlacement(const std::vector<WorldObject>& objects)
            : m_objects{objects}
        {
        }

        // The free spot nearest (x, z), searching outward on a ring of cells.
        std::pair<float, float> FreeSpot(float x, float z) const;
        // Where new things go when no point was given: in front of everything.
        std::pair<float, float> Frontier() const;
        // Like FreeSpot, but never inside the folder pad rectangle.
        std::pair<float, float> FreeSpotOutside(float x, float z, float padMinX, float padMaxX, float padMinZ, float padMaxZ) const;

    private:
        bool IsFree(float x, float z) const;

        const std::vector<WorldObject>& m_objects;
    };
}
