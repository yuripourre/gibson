#include "BuiltinProtocol.h"

#include "handlers/ConnectionHandlers.h"
#include "handlers/ControlHandlers.h"
#include "handlers/FileHandlers.h"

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

        protocol.control.Add(std::make_unique<SubscribeHandler>());
        protocol.control.Add(std::make_unique<UnsubscribeHandler>());
        protocol.control.Add(std::make_unique<StatsHandler>());
        protocol.control.Add(std::make_unique<GenJobHandler>());
        protocol.control.Add(std::make_unique<WorkersHandler>());
        protocol.control.Add(std::make_unique<PortNamesHandler>());
        protocol.control.Add(std::make_unique<WebPortHandler>());
        protocol.control.Add(std::make_unique<ShowFlagHandler>());
        protocol.control.Add(std::make_unique<CpuTempHandler>());
        protocol.control.Add(std::make_unique<NetLinksHandler>());
        protocol.control.Add(std::make_unique<PrismModelHandler>());
        protocol.control.Add(std::make_unique<GenerationHandler>());
        protocol.control.Add(std::make_unique<GoodbyeHandler>());
    }
}
