#include "PairQueue.h"

#include <algorithm>
#include <cctype>

namespace Gibson
{
    namespace
    {
        void Decline(const PairQueue::Answer& answer)
        {
            if (answer)
            {
                answer(false);
            }
        }
    }

    std::string NormalizePairCode(const std::string& typed)
    {
        std::string digits;
        for (const char c : typed)
        {
            if (std::isdigit(static_cast<unsigned char>(c)))
            {
                digits += c;
            }
        }
        return digits;
    }

    void PairQueue::Add(const PairPrompt& prompt, Answer answer, double now)
    {
        Expire(now);
        for (auto entry = m_entries.begin(); entry != m_entries.end();)
        {
            if (entry->pending.fingerprint == prompt.fingerprint)
            {
                Decline(entry->answer);
                entry = m_entries.erase(entry);
            }
            else
            {
                ++entry;
            }
        }
        while (m_entries.size() >= MaxPendingPairs)
        {
            Decline(m_entries.front().answer);
            m_entries.erase(m_entries.begin());
        }
        m_entries.push_back({{prompt.fingerprint, prompt.name, NormalizePairCode(prompt.code), now + PairPromptSeconds}, std::move(answer)});
    }

    PairQueue::Outcome PairQueue::Respond(const std::string& code, bool accept, double now, PendingPair* which)
    {
        Expire(now);
        const std::string wanted = NormalizePairCode(code);
        if (wanted.empty())
        {
            return Outcome::NotFound;
        }
        const auto matches = [&](const Entry& entry) { return entry.pending.code == wanted; };
        const auto found = std::find_if(m_entries.begin(), m_entries.end(), matches);
        if (found == m_entries.end())
        {
            return Outcome::NotFound;
        }
        if (std::count_if(m_entries.begin(), m_entries.end(), matches) > 1)
        {
            return Outcome::Ambiguous;
        }
        Entry entry = std::move(*found);
        m_entries.erase(found);
        if (which != nullptr)
        {
            *which = entry.pending;
        }
        if (entry.answer)
        {
            entry.answer(accept);
        }
        return Outcome::Answered;
    }

    std::vector<PendingPair> PairQueue::Pending(double now)
    {
        Expire(now);
        std::vector<PendingPair> pending;
        for (const Entry& entry : m_entries)
        {
            pending.push_back(entry.pending);
        }
        return pending;
    }

    void PairQueue::Expire(double now)
    {
        // The pairing thread has given up on these already; nothing to tell it.
        std::erase_if(m_entries, [now](const Entry& entry) { return entry.pending.expiresAt <= now; });
    }
}
