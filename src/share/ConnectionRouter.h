#pragma once

// What a new connection from another computer wants, from its first frame:
// to say hello, to open the control link, or (anything else) to make bulk
// requests. Each is a ConnectionHandler. Whoever connects got in through ssh,
// so none of them asks who it is.

#include "Channel.h"

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace Gibson
{
    struct ConnectionSession
    {
        Channel& channel;
        // The other computer's id, and where it connected from.
        const std::string& peer;
        const std::string& address;
    };

    class ConnectionHandler
    {
    public:
        virtual ~ConnectionHandler() = default;
        // The first frame's verb this handles; empty for the fallback.
        virtual std::string_view Verb() const = 0;
        virtual void Handle(ConnectionSession& session, Fields first) = 0;
    };

    class ConnectionRouter
    {
    public:
        void Add(std::unique_ptr<ConnectionHandler> handler);
        // Takes what no verb claims (the bulk requests).
        void SetFallback(std::unique_ptr<ConnectionHandler> handler);
        ConnectionHandler* Find(std::string_view verb) const;
        // Hands the first frame to the handler for its verb.
        void Dispatch(ConnectionSession& session, Fields first) const;

    private:
        std::vector<std::unique_ptr<ConnectionHandler>> m_handlers;
        std::unique_ptr<ConnectionHandler> m_fallback;
    };
}
