#pragma once

// What a new connection from another computer wants, from its first frame:
// to say hello, to pair, to open the control link, or (anything else) to
// make bulk requests. Each is a ConnectionHandler; the router also says who
// has to be paired first.

#include "Channel.h"

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace Gibson
{
    class GuardedPeerBook;

    struct ConnectionSession
    {
        Channel& channel;
        // The other computer's certificate fingerprint, and where it connected from.
        const std::string& peer;
        const std::string& address;
    };

    class ConnectionHandler
    {
    public:
        virtual ~ConnectionHandler() = default;
        // The first frame's verb this handles; empty for the fallback.
        virtual std::string_view Verb() const = 0;
        // True when only paired computers may be served.
        virtual bool NeedsPairing() const { return true; }
        virtual void Handle(ConnectionSession& session, Fields first) = 0;
    };

    class ConnectionRouter
    {
    public:
        void Add(std::unique_ptr<ConnectionHandler> handler);
        // Takes what no verb claims (the bulk requests).
        void SetFallback(std::unique_ptr<ConnectionHandler> handler);
        ConnectionHandler* Find(std::string_view verb) const;
        // Refuses the unpaired where a handler needs pairing, then hands over.
        void Dispatch(ConnectionSession& session, Fields first, const GuardedPeerBook& book) const;

    private:
        std::vector<std::unique_ptr<ConnectionHandler>> m_handlers;
        std::unique_ptr<ConnectionHandler> m_fallback;
    };
}
