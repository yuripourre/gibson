#pragma once

// The protocol this version speaks, as the three routers: what a connection
// starts with, the bulk requests, and the control link's frames. To add a
// verb, write a Plugin (see Plugin.h) and give it to ShareService::AddPlugin
// before Start(); only the core of the protocol (hello, files, the control
// link) is built in here.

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

    // What the built-in handlers use.
    struct ProtocolParts
    {
        const std::string& selfName;
        // The account Gibson runs as, which others log in as.
        const std::string& selfUser;
        LinkManager& links;
        BulkServer& bulkServer;
    };

    // Fills `protocol` with the built-in handlers.
    void MakeBuiltinProtocol(ShareProtocol& protocol, const ProtocolParts& parts);
}
