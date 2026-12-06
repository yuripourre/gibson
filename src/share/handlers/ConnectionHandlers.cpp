#include "handlers/ConnectionHandlers.h"

namespace Gibson
{
    void HelloHandler::Handle(ConnectionSession& session, Fields)
    {
        session.channel.WriteFrame({"OK", m_selfName, m_selfUser});
    }

    void ControlLinkHandler::Handle(ConnectionSession& session, Fields)
    {
        if (session.channel.WriteFrame({"OK"}))
        {
            m_links.Run(session.channel, false);
        }
    }

    void BulkConnectionHandler::Handle(ConnectionSession& session, Fields first)
    {
        m_server.Serve(session.channel, std::move(first));
    }
}
