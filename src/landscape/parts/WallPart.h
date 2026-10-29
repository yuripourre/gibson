#pragma once

#include "LandPart.h"

#include <vector>

namespace Gibson
{
    // The wall behind the river: a section per disk, filled and lit, its
    // frames reddened by I/O stalls. Runs after RiverPart, which says where.
    class WallPart : public LandPart
    {
    public:
        void Update(const SystemSnapshot& snapshot, LandContext& context) override;
        void Build(LandContext& context, LandGeometry& out) const override;

    private:
        std::vector<float> m_fill;
        std::vector<float> m_io;
        float m_stall{};
    };
}
