#pragma once

// The client side of a request to a paired computer: log in with ssh (tracked),
// ask, and read the OK or ERR that comes back.

#include "ChannelTracker.h"

#include <functional>
#include <string>

namespace Gibson
{
    class BulkClient
    {
    public:
        // Who to log in as on a paired computer, by its id (empty: whatever ssh would use).
        using UserOf = std::function<std::string(const std::string& fingerprint)>;

        BulkClient(const Identity& identity, ChannelTracker& tracker, UserOf userOf = {})
            : m_identity{identity}
            , m_tracker{tracker}
            , m_userOf{std::move(userOf)}
        {
        }

        // A tracked channel to the computer `fingerprint` at `address` (its ssh `port`), logged in
        // as `user` (empty: the account the peer book has for it), or an empty one (and `error`).
        TrackedChannel Connect(const std::string& address, uint16_t port, const std::string& fingerprint, std::string& error,
            const std::string& user = {}) const;

        // Sends `request` and reads the reply; true when it starts with OK.
        static bool Exchange(Channel& channel, const Fields& request, Fields& reply);
        // The reason in an ERR reply, or `fallback` when there is none.
        static std::string ReasonOf(const Fields& reply, const std::string& fallback = "no answer");

    private:
        const Identity& m_identity;
        ChannelTracker& m_tracker;
        UserOf m_userOf;
    };
}
