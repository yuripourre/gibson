#include "BulkServer.h"

namespace Gibson
{
    void BulkServer::Serve(Channel& channel, Fields first)
    {
        BulkSession session(channel, m_services);
        Fields request = std::move(first);
        do
        {
            // A computer that was blocked while its connection lived is let go.
            if (m_services.book.IsBlocked(session.peer))
            {
                channel.WriteFrame({"ERR", "refused"});
                break;
            }
            if (!request.empty() && m_router.Dispatch(session, request) == BulkNext::End)
            {
                break;
            }
        } while (!m_pool.Stopping() && channel.ReadFrame(request));

        if (session.received > 0 && m_received)
        {
            m_received({session.peer, session.received, session.Sender()});
        }
    }
}
