#include "PromptThrottle.h"

namespace Gibson
{
    bool PromptThrottle::TryBegin(const std::string& peer, double now)
    {
        std::lock_guard lock(m_mutex);
        while (!m_times.empty() && now - m_times.front() > PromptWindowSeconds)
        {
            m_times.pop_front();
        }
        const auto cooldown = m_cooldown.find(peer);
        if (m_pending || static_cast<int>(m_times.size()) >= MaxPromptsPerMinute || (cooldown != m_cooldown.end() && cooldown->second > now))
        {
            return false;
        }
        m_pending = true;
        m_times.push_back(now);
        return true;
    }

    void PromptThrottle::End(const std::string& peer, bool accepted, double now)
    {
        std::lock_guard lock(m_mutex);
        m_pending = false;
        if (!accepted)
        {
            m_cooldown[peer] = now + DeclineCooldownSeconds;
        }
    }
}
