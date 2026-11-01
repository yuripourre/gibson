#pragma once

#include "LandPart.h"
#include "VideoTank.h"

namespace Gibson
{
    class VideoPart : public LandPart
    {
    public:
        void Update(const SystemSnapshot& snapshot, LandContext& context) override;
        void Build(LandContext& context, LandGeometry& out) const override;

    private:
        VideoState m_state;
    };
}
