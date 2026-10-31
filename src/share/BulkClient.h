#pragma once

// The client side of a request to a paired computer: connect (tracked),
// ask, and read the OK or ERR that comes back.

#include "ChannelTracker.h"

#include <string>

namespace Gibson
{
    class BulkClient
    {
    public:
        BulkClient(const Identity& identity, ChannelTracker& tracker)
            : m_identity{identity}
            , m_tracker{tracker}
        {
        }

        // A tracked channel pinned to `fingerprint`, or an empty one (and `error`).
        TrackedChannel Connect(const std::string& address, uint16_t port, const std::string& fingerprint, std::string& error) const;

        // Sends `request` and reads the reply; true when it starts with OK.
        static bool Exchange(Channel& channel, const Fields& request, Fields& reply);
        // The reason in an ERR reply, or `fallback` when there is none.
        static std::string ReasonOf(const Fields& reply, const std::string& fallback = "no answer");

    private:
        const Identity& m_identity;
        ChannelTracker& m_tracker;
    };
}
