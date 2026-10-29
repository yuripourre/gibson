#pragma once

#include "LandPart.h"
#include "Sky.h"

namespace Gibson
{
    // The sky: memory in use, swap and memory pressure (SkyFor).
    class SkyPart : public LandPart
    {
    public:
        void Update(const SystemSnapshot& snapshot, LandContext& context) override;
        void Build(LandContext&, LandGeometry&) const override {}
        SkyColors Colors(bool dark) const { return SkyFor(dark, m_memory, m_swap, m_pressure); }

    private:
        float m_memory{}, m_swap{}, m_pressure{};
    };
}
