#pragma once

#include "LandPart.h"

#include <vector>

namespace Gibson
{
    // The wall in front of the river: a section per disk, filled and lit, its
    // frames reddened by I/O stalls. It stands at the river's near edge.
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
