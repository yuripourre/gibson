#pragma once

// The protocol this version speaks, as the three routers: what a connection
// starts with, the bulk requests, and the control link's frames. To add a
// verb, write its handler and add it in MakeBuiltinProtocol (or, from
// outside, on ShareService::Protocol() before Start()).

#include "BulkRouter.h"
#include "ConnectionRouter.h"
#include "ControlRouter.h"

namespace Gibson
{
    struct ShareProtocol
    {
        ConnectionRouter connection;
        BulkRouter bulk;
        ControlRouter control;
    };

    class BulkServer;
    class LinkManager;
    class Pairing;

    // What the built-in handlers use.
    struct ProtocolParts
    {
        const std::string& selfName;
        Pairing& pairing;
        LinkManager& links;
        BulkServer& bulkServer;
    };

    // Fills `protocol` with the built-in handlers.
    void MakeBuiltinProtocol(ShareProtocol& protocol, const ProtocolParts& parts);
}
