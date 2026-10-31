#pragma once

// Runs the control links to paired computers: dials them, and for each link
// (dialed or accepted) keeps a writer thread, tells the new link what we
// want, reads its frames into the ControlRouter, and reports it up or down.

#include "BulkClient.h"
#include "ControlRouter.h"
#include "ShareFolderWatch.h"

#include <functional>
#include <string>

namespace Gibson
{
    class LinkManager
    {
    public:
        LinkManager(ControlServices& services, const ControlRouter& router, const BulkClient& client, const Identity& identity,
            const ShareFolderWatch& folder)
            : m_services{services}
            , m_router{router}
            , m_client{client}
            , m_identity{identity}
            , m_folder{folder}
        {
        }

        // Connects to a paired computer on a worker thread; `failed` runs on
        // the main thread when it could not be done.
        void Dial(const std::string& fingerprint, const std::string& address, uint16_t port, std::function<void()> failed);
        // Serves a link on `channel` until it ends (the caller's worker thread).
        void Run(Channel& channel, bool outgoing);

    private:
        ControlServices& m_services;
        const ControlRouter& m_router;
        const BulkClient& m_client;
        const Identity& m_identity;
        const ShareFolderWatch& m_folder;
    };
}
