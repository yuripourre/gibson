#include "handlers/PrismHandlers.h"

#include "PrismMeshes.h"
#include "ShareClock.h"
#include "Wire.h"

#include <string>
#include <vector>

namespace Gibson
{
    BulkNext PrismMeshHandler::Handle(BulkSession& session, const Fields& request)
    {
        const std::vector<uint8_t> bytes = ValidMeshKey(request[1]) ? session.services.prism.Read(request[1]) : std::vector<uint8_t>{};
        if (bytes.empty())
        {
            session.channel.WriteFrame({"ERR", "That model is not on its prism any more."});
            return BulkNext::Continue;
        }
        Channel& channel = session.channel;
        const bool ok = channel.WriteFrame({"OK", std::to_string(bytes.size())}) &&
            channel.WriteAll(reinterpret_cast<const char*>(bytes.data()), bytes.size());
        return ok ? BulkNext::Continue : BulkNext::End;
    }

    BulkNext SetPrismHandler::Handle(BulkSession& session, const Fields& request)
    {
        Channel& channel = session.channel;
        if (request.size() == 1)
        {
            if (!session.services.prism.Set(session.peer, {}, {}))
            {
                channel.WriteFrame({"ERR", "That computer cannot take a model now."});
                return BulkNext::Continue;
            }
            return channel.WriteFrame({"OK"}) ? BulkNext::Continue : BulkNext::End;
        }
        const std::string& key = request[1];
        const uint64_t size = Number(request[2]);
        if (!ValidMeshKey(key) || size == 0 || size > MaxPrismMeshBytes)
        {
            channel.WriteFrame({"ERR", "That model is too big for a prism."});
            return BulkNext::Continue;
        }
        if (!channel.WriteFrame({"OK"}))
        {
            return BulkNext::End;
        }
        std::vector<uint8_t> bytes(static_cast<size_t>(size));
        if (!channel.ReadExactly(reinterpret_cast<char*>(bytes.data()), bytes.size()))
        {
            return BulkNext::End;
        }
        // What came is what the key names; the app checks it is a sound mesh before keeping it.
        const std::string got = Sha256Hex(std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
        if (got != key)
        {
            channel.WriteFrame({"ERR", "The model did not arrive whole."});
            return BulkNext::End;
        }
        if (!session.services.prism.Set(session.peer, key, std::move(bytes)))
        {
            channel.WriteFrame({"ERR", "That computer cannot take a model now."});
            return BulkNext::End;
        }
        return channel.WriteFrame({"OK"}) ? BulkNext::Continue : BulkNext::End;
    }
}
