#include "SkyPart.h"

#include <algorithm>

namespace Gibson
{
    void SkyPart::Update(const SystemSnapshot& s, LandContext&)
    {
        Snap(m_memory, s.memTotal > 0 ? static_cast<float>(s.memUsed / s.memTotal) : 0, 0.01f);
        Snap(m_swap, s.swapTotal > 0 ? static_cast<float>(s.swapUsed / s.swapTotal) : 0, 0.01f);
        Snap(m_pressure, static_cast<float>(std::min(1.0, s.memPressure / 20)), 0.05f);
    }
}
