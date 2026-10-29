#pragma once

#include "LandPart.h"
#include "Obelisk.h"

namespace Gibson
{
    // The obelisk: load per core, heat, CPU stalls and throttling.
    class CpuPart : public LandPart
    {
    public:
        // How long a throttle keeps the ring up, so it does not flicker (s).
        static constexpr float ThrottleHold = 30;

        void Update(const SystemSnapshot& snapshot, LandContext& context) override;
        void Build(LandContext& context, LandGeometry& out) const override;
        void Rebase(float seconds) override { m_throttledAt -= seconds; }

    private:
        ObeliskState m_state;
        float m_celsius{};
        // When (landscape clock) the package last throttled.
        float m_throttledAt{-1e9f};
    };
}
