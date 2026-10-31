#include "BulkRouter.h"

namespace Gibson
{
    const std::string& BulkSession::Sender()
    {
        if (m_sender.empty())
        {
            m_sender = ShareFs::SafeFolderName(services.book.NameOf(peer), peer);
        }
        return m_sender;
    }

    void BulkRouter::Add(std::unique_ptr<BulkHandler> handler)
    {
        m_handlers.push_back(std::move(handler));
    }

    BulkHandler* BulkRouter::Find(const Fields& request) const
    {
        if (request.empty())
        {
            return nullptr;
        }
        for (const auto& handler : m_handlers)
        {
            if (handler->Verb() == request[0] && handler->FieldCount() == request.size())
            {
                return handler.get();
            }
        }
        return nullptr;
    }

    BulkNext BulkRouter::Dispatch(BulkSession& session, const Fields& request) const
    {
        if (BulkHandler* handler = Find(request))
        {
            return handler->Handle(session, request);
        }
        session.channel.WriteFrame({"ERR", "unknown request"});
        return BulkNext::Continue;
    }
}
