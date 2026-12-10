#pragma once

// The live control links, one per paired computer, and which of those
// computers are watching our stats. Safe to use from any thread.

#include "ControlLink.h"

#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <vector>

namespace Gibson
{
    class LinkRegistry
    {
    public:
        // Makes `link` the one for `fingerprint`. When two computers dialed
        // each other at once, the link the lower fingerprint dialed wins: false
        // (and nothing changes) when the existing one should stay.
        bool Install(const std::string& fingerprint, const std::string& selfFingerprint, const std::shared_ptr<ControlLink>& link);
        // The link ended. True when it was still the current one (and is now removed).
        bool Release(const std::string& fingerprint, const std::shared_ptr<ControlLink>& link);
        // Cuts the link to `fingerprint` and forgets its subscription.
        void Drop(const std::string& fingerprint);

        void SendAll(const Fields& fields);
        // To one computer, when it is linked.
        void SendTo(const std::string& fingerprint, const Fields& fields);
        // To the computers that watch our stats.
        void SendToSubscribers(const Fields& fields);
        std::vector<std::shared_ptr<ControlLink>> All() const;

        void Subscribe(const std::string& fingerprint);
        void Unsubscribe(const std::string& fingerprint);
        bool HasSubscribers() const;

    private:
        static bool Preferred(bool outgoing, const std::string& selfFingerprint, const std::string& fingerprint);

        mutable std::mutex m_mutex;
        std::map<std::string, std::shared_ptr<ControlLink>> m_links;
        std::set<std::string> m_subscribers;
    };
}
