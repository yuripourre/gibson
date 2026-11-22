#include "handlers/UpdateHandler.h"

#include "Channel.h"
#include "ShareClock.h"
#include "UpdateInbox.h"

#include <algorithm>
#include <vector>

namespace Gibson
{
    BulkNext UpdateHandler::Handle(BulkSession& session, const Fields& request)
    {
        Channel& channel = session.channel;
        const uint64_t size = Number(request[1]);
        std::string error;
        std::unique_ptr<UpdateReceiving> receiving = session.services.updates.Begin(size, error);
        if (!receiving)
        {
            channel.WriteFrame({"ERR", error});
            return BulkNext::End;
        }
        if (!channel.WriteFrame({"OK"}))
        {
            return BulkNext::End;
        }
        std::vector<char> buffer(ChunkBytes);
        uint64_t left = size;
        bool ok = true;
        while (ok && left > 0)
        {
            const size_t want = static_cast<size_t>(std::min<uint64_t>(left, buffer.size()));
            ok = channel.ReadExactly(buffer.data(), want) && receiving->Write(buffer.data(), want);
            left -= want;
        }
        if (!ok || !receiving->Commit())
        {
            channel.WriteFrame({"ERR", "write failed"});
            return BulkNext::End;
        }
        // Release the inbox before telling anyone, so a quick second update is not refused.
        const std::string archive = receiving->Path();
        receiving.reset();
        session.services.updates.Announce(session.peer, archive);
        return channel.WriteFrame({"OK"}) ? BulkNext::Continue : BulkNext::End;
    }
}
