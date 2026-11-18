#include "Backoff.h"

#include <algorithm>

namespace Gibson
{
    int RestartBackoff::OnExit(double ranSeconds)
    {
        if (ranSeconds > HealthyRunSeconds)
        {
            m_next = MinDelay;
        }
        const int delay = m_next;
        m_next = std::min(MaxDelay, m_next * 2);
        return delay;
    }
}
