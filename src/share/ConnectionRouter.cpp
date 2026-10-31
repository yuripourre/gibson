#include "ConnectionRouter.h"

#include "GuardedPeerBook.h"

namespace Gibson
{
    void ConnectionRouter::Add(std::unique_ptr<ConnectionHandler> handler)
    {
        m_handlers.push_back(std::move(handler));
    }

    void ConnectionRouter::SetFallback(std::unique_ptr<ConnectionHandler> handler)
    {
        m_fallback = std::move(handler);
    }

    ConnectionHandler* ConnectionRouter::Find(std::string_view verb) const
    {
        for (const auto& handler : m_handlers)
        {
            if (handler->Verb() == verb)
            {
                return handler.get();
            }
        }
        return m_fallback.get();
    }

    void ConnectionRouter::Dispatch(ConnectionSession& session, Fields first, const GuardedPeerBook& book) const
    {
        if (first.empty())
        {
            return;
        }
        ConnectionHandler* handler = Find(first[0]);
        if (handler == nullptr)
        {
            session.channel.WriteFrame({"ERR", "unknown request"});
            return;
        }
        if (handler->NeedsPairing() && !book.IsPaired(session.peer))
        {
            session.channel.WriteFrame({"ERR", "not paired"});
            return;
        }
        handler->Handle(session, std::move(first));
    }
}
