#pragma once

#include "LandPart.h"
#include "Obelisk.h"

namespace Gibson
{
    // The obelisk: load per core, heat, and CPU stalls.
    class CpuPart : public LandPart
    {
    public:
        void Update(const SystemSnapshot& snapshot, LandContext& context) override;
        void Build(LandContext& context, LandGeometry& out) const override;

    private:
        ObeliskState m_state;
        float m_celsius{};
    };
}
