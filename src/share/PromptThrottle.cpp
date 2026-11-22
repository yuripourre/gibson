#include "PromptThrottle.h"

#include <iterator>

namespace Gibson
{
    namespace
    {
        bool Cooling(std::map<std::string, double>& cooldowns, const std::string& key, double now)
        {
            // Those that ran out are let go, so the table stays small however many come.
            for (auto it = cooldowns.begin(); it != cooldowns.end();)
            {
                it = it->second <= now ? cooldowns.erase(it) : std::next(it);
            }
            return cooldowns.count(key) > 0;
        }
    }

    bool PromptThrottle::TryBegin(const std::string& peer, const std::string& address, double now)
    {
        std::lock_guard lock(m_mutex);
        while (!m_times.empty() && now - m_times.front() > PromptWindowSeconds)
        {
            m_times.pop_front();
        }
        const bool cooling = Cooling(m_cooldown, peer, now);
        const bool addressCooling = Cooling(m_addressCooldown, address, now);
        if (m_pending || static_cast<int>(m_times.size()) >= MaxPromptsPerMinute || cooling || addressCooling)
        {
            return false;
        }
        m_pending = true;
        m_times.push_back(now);
        return true;
    }

    void PromptThrottle::End(const std::string& peer, const std::string& address, bool accepted, double now)
    {
        std::lock_guard lock(m_mutex);
        m_pending = false;
        if (!accepted)
        {
            m_cooldown[peer] = now + DeclineCooldownSeconds;
            if (!address.empty())
            {
                m_addressCooldown[address] = now + DeclineCooldownSeconds;
            }
        }
    }
}
