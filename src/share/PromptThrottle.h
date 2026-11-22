#pragma once

// Decides whether a stranger may bring up a pairing prompt: one at a time, a
// few a minute, and none for one that was just declined. Time is passed in,
// so it tests without waiting. Safe to use from any thread.

#include <deque>
#include <map>
#include <mutex>
#include <string>

namespace Gibson
{
    constexpr double DeclineCooldownSeconds = 120;
    constexpr int MaxPromptsPerMinute = 4;
    constexpr double PromptWindowSeconds = 60;

    class PromptThrottle
    {
    public:
        // True (and a prompt is now pending) when `peer`, calling from `address`,
        // may be asked about at `now`.
        bool TryBegin(const std::string& peer, const std::string& address, double now);
        // The prompt is over; a declined peer waits out the cooldown, and so does
        // its address, since a certificate costs a stranger nothing to make anew.
        void End(const std::string& peer, const std::string& address, bool accepted, double now);

    private:
        std::mutex m_mutex;
        std::deque<double> m_times;
        std::map<std::string, double> m_cooldown;        // by fingerprint
        std::map<std::string, double> m_addressCooldown; // by address
        bool m_pending{};
    };
}
