#include "CpuPart.h"

namespace Gibson
{
    void CpuPart::Update(const SystemSnapshot& s, LandContext& context)
    {
        Snap(m_state.cpu, s.cpu, 0.05f);
        m_state.cores.resize(s.cores.size());
        for (size_t i = 0; i < s.cores.size(); ++i)
        {
            Snap(m_state.cores[i], s.cores[i], 0.1f);
        }
        Snap(m_celsius, static_cast<float>(s.packageTemp), 5);
        m_state.celsius = static_cast<int>(m_celsius);
        Snap(m_state.stall, StallLevel(s.cpuPressure), 0.05f);
        if (s.throttling)
        {
            m_throttledAt = context.now;
        }
        m_state.throttling = context.now - m_throttledAt < ThrottleHold;
    }

    void CpuPart::Build(LandContext& context, LandGeometry& out) const
    {
        BuildObelisk(context.district, m_state, *context.snapshot, context.dark, out);
    }
}
