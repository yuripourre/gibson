#include "RiverPart.h"

namespace Gibson
{
    void RiverPart::Update(const SystemSnapshot& s, LandContext&)
    {
        Snap(m_lanes.downWidth, LaneWidth(s.rxRate), 0.1f);
        Snap(m_lanes.upWidth, LaneWidth(s.txRate), 0.1f);
        m_lanes.downSpeed = LaneSpeed(s.rxRate);
        m_lanes.upSpeed = LaneSpeed(s.txRate);
        Snap(m_lanes.strain, RetransmitStrain(s.retransmit), 0.1f);
    }

    void RiverPart::Build(LandContext& context, LandGeometry& out) const
    {
        context.riverBack = BuildRiver(context.district, m_lanes, *context.snapshot, context.remotes.size(), context.dark, out);
    }

    Motion RiverPart::MotionAt(const LandContext& context, float) const
    {
        return context.hasArea && (m_lanes.downSpeed > 0 || m_lanes.upSpeed > 0) ? Motion::Smooth : Motion::None;
    }
}
