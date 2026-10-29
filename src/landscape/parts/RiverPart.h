#pragma once

#include "LandPart.h"
#include "River.h"

namespace Gibson
{
    // The river: download and upload lanes, flowing with traffic, muddied by
    // retransmissions; hands on its far edge for the wall.
    class RiverPart : public LandPart
    {
    public:
        void Update(const SystemSnapshot& snapshot, LandContext& context) override;
        void Build(LandContext& context, LandGeometry& out) const override;
        Motion MotionAt(const LandContext& context, float now) const override;

        const RiverLanes& Lanes() const { return m_lanes; }

    private:
        RiverLanes m_lanes{};
    };
}
