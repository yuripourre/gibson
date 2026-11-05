#include "BuiltinProtocol.h"

#include "handlers/ConnectionHandlers.h"
#include "handlers/ControlHandlers.h"
#include "handlers/ExecHandler.h"
#include "handlers/FileHandlers.h"
#include "handlers/UpdateHandler.h"

namespace Gibson
{
    void MakeBuiltinProtocol(ShareProtocol& protocol, const ProtocolParts& parts)
    {
        protocol.connection.Add(std::make_unique<HelloHandler>(parts.selfName));
        protocol.connection.Add(std::make_unique<PairHandler>(parts.pairing));
        protocol.connection.Add(std::make_unique<ControlLinkHandler>(parts.links));
        protocol.connection.SetFallback(std::make_unique<BulkConnectionHandler>(parts.bulkServer));

        protocol.bulk.Add(std::make_unique<ListHandler>());
        protocol.bulk.Add(std::make_unique<GetHandler>());
        protocol.bulk.Add(std::make_unique<MkdirHandler>());
        protocol.bulk.Add(std::make_unique<PutHandler>());
        protocol.bulk.Add(std::make_unique<ExecHandler>());
        protocol.bulk.Add(std::make_unique<CommandsHandler>());
        protocol.bulk.Add(std::make_unique<UpdateHandler>());

        protocol.control.Add(std::make_unique<SubscribeHandler>());
        protocol.control.Add(std::make_unique<UnsubscribeHandler>());
        protocol.control.Add(std::make_unique<StatsHandler>());
        protocol.control.Add(std::make_unique<GenerationHandler>());
        protocol.control.Add(std::make_unique<GoodbyeHandler>());
    }
}
