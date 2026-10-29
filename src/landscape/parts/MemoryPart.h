#pragma once

#include "LandPart.h"
#include "MemoryTank.h"

namespace Gibson
{
    // The memory tank, and processes killed for memory: sparks off the app
    // that lost the memory (or the tank), and a count that stays up for an
    // hour. Runs after AppsPart, which says where that app stands.
    class MemoryPart : public LandPart
    {
    public:
        // How long the count stays up (µs).
        static constexpr int64_t KillMemory = 3600LL * 1'000'000;

        void Update(const SystemSnapshot& snapshot, LandContext& context) override;
        void Build(LandContext& context, LandGeometry& out) const override;

    private:
        MemoryState m_state;
        int64_t m_killedAt{};
    };
}
