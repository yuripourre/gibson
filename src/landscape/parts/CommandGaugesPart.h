#pragma once

#include "LandPart.h"

namespace Gibson
{
    // Each running command's gauges, heartbeat, status line and traces, and
    // a pulse when it opens a connection.
    class CommandGaugesPart : public LandPart
    {
    public:
        void Update(const SystemSnapshot& snapshot, LandContext& context) override;
        void Build(LandContext& context, LandGeometry& out) const override;
        bool NeedsSnapshot() const override { return false; }
        Motion MotionAt(const LandContext& context, float now) const override;
        bool ChangesOverTime(const LandContext& context, float now) const override;
    };
}
