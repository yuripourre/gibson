#pragma once

#include "LandPart.h"

namespace Gibson
{
    // A trace to every remote host (handed on as `remotes`), with pulses for
    // new connections and sparks for failures.
    class CircuitsPart : public LandPart
    {
    public:
        static constexpr size_t MaxRemotes = 24;

        void Update(const SystemSnapshot& snapshot, LandContext& context) override;
        void Build(LandContext& context, LandGeometry& out) const override;
        bool NeedsSnapshot() const override { return false; }
    };
}
