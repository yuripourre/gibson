#pragma once

// Requests a paired computer makes on a short-lived connection: list, get,
// make a folder, put a file. Each verb is a BulkHandler; the router finds the
// one for a request, so a new verb is one new handler and one Add().

#include "Channel.h"
#include "GenJobs.h"
#include "Generation.h"
#include "GuardedPeerBook.h"
#include "LlmServe.h"
#include "PrismMeshes.h"
#include "RemoteExec.h"
#include "ShareFolderWatch.h"
#include "ShareFs.h"
#include "SharedCommands.h"
#include "Show.h"
#include "UpdateInbox.h"

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace Gibson
{
    // What handlers may reach on this machine.
    struct BulkServices
    {
        ShareFs& fs;
        GuardedPeerBook& book;
        const ShareFolderWatch& folder;
        const ExecSettings& exec;
        const SharedCommandBook& commands;
        UpdateInbox& updates;
        const GenSettings& gen;
        GenJobs& jobs;
        const PrismMeshes& prism;
        LlmServe& llm;
        // Opens a dropped picture or video fullscreen. Null when this build has none.
        ShowStage* show{};
    };

    // One connection's requests, from one paired computer.
    class BulkSession
    {
    public:
        BulkSession(Channel& channel, BulkServices& services)
            : channel{channel}
            , services{services}
            , peer{channel.PeerFingerprint()}
        {
        }

        Channel& channel;
        BulkServices& services;
        const std::string peer;
        // Files received over this connection.
        int received{};

        // The folder under Received/ that this computer's files go to.
        const std::string& Sender();

    private:
        std::string m_sender;
    };

    // Whether the connection goes on after a request.
    enum class BulkNext
    {
        Continue,
        End,
    };

    class BulkHandler
    {
    public:
        virtual ~BulkHandler() = default;
        virtual std::string_view Verb() const = 0;
        // How many fields the request has, the verb included.
        virtual size_t FieldCount() const = 0;
        // Answers on the channel.
        virtual BulkNext Handle(BulkSession& session, const Fields& request) = 0;
    };

    class BulkRouter
    {
    public:
        void Add(std::unique_ptr<BulkHandler> handler);
        // The handler for this verb and field count, or null.
        BulkHandler* Find(const Fields& request) const;
        // Runs the handler; an unknown request is answered with an error.
        BulkNext Dispatch(BulkSession& session, const Fields& request) const;

    private:
        std::vector<std::unique_ptr<BulkHandler>> m_handlers;
    };
}
