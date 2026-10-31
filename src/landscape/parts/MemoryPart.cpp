#include "MemoryPart.h"

#include "Theme.h"

#include <cmath>

namespace Gibson
{
    void MemoryPart::Update(const SystemSnapshot& s, LandContext& context)
    {
        Snap(m_state.used, s.memTotal > 0 ? static_cast<float>(s.memUsed / s.memTotal) : 0, 0.01f);
        Snap(m_state.swap, s.swapTotal > 0 ? static_cast<float>(s.swapUsed / s.swapTotal) : 0, 0.01f);
        if (s.oomKills > 0)
        {
            const Vec3 from = context.memoryLoss.value_or(MemoryPlace(context.district));
            if (context.hasArea)
            {
                for (int k = 0; k < 8; ++k)
                {
                    const float angle = Pi * static_cast<float>(k) / 4;
                    AddPulse(*context.pulses, from.x, from.z, from.x + std::cos(angle) * 1.8f, from.z + std::sin(angle) * 1.8f,
                        context.now + 0.04f * static_cast<float>(k), SignalsFor(context.dark).hot, 0.2f);
                }
            }
            m_state.killed += s.oomKills;
            m_killedAt = context.wallUs;
        }
        else if (m_state.killed > 0 && context.wallUs - m_killedAt > KillMemory)
        {
            m_state.killed = 0;
        }
    }

    void MemoryPart::Build(LandContext& context, LandGeometry& out) const
    {
        BuildMemory(context.district, m_state, *context.snapshot, context.dark, out);
    }
}
