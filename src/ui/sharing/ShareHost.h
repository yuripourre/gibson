#pragma once

#include "AppContext.h"
#include "LlmEndpoint.h"
#include "ShareService.h"
#include "ShareSetup.h"
#ifndef _WIN32
#include "DeskClient.h"
#endif

#include <memory>
#include <string>

namespace Gibson
{
    // Owns the ShareService and what it needs to run: the identity lock (two
    // Gibsons of one user must not share from the same data folder), its
    // folders, and the token that tells callbacks the host is gone. Null
    // service when sharing is off or another Gibson holds the lock.
    class ShareHost
    {
    public:
        explicit ShareHost(AppContext& app);
        ~ShareHost();
        ShareHost(const ShareHost&) = delete;
        ShareHost& operator=(const ShareHost&) = delete;

        // Takes the lock and starts the service; false (and nothing running) when it cannot.
        bool Start(ShareCallbacks callbacks);
        // Drops the service and the lock. Callbacks holding Alive() see it expire first.
        void Stop();

        bool Active() const { return Service() != nullptr; }
        // What the desktop asks of the service (ShareApi.h); null when sharing is not running.
        ShareApi* Service() { return m_service ? static_cast<ShareApi*>(m_service.get()) : DeskService(); }
        const ShareApi* Service() const { return const_cast<ShareHost*>(this)->Service(); }
        // The desktop is a shell over the Gibson service (desk.sock): it shares nothing itself. On Linux
        // unless GIBSON_IN_PROCESS=1, or no service can run here (no systemd user manager).
        bool Shell() const;
        // Expires when the host stops: callbacks that outlive it check this.
        std::weak_ptr<int> Alive() const { return m_alive; }

        bool IsSelf(const std::string& fingerprint) const;
        // The uri of this computer's shared folder.
        std::string OwnShareUri() const;

    private:
        AppContext& m_app;
        ShareApi* DeskService();
        // Whether the service answers on its desk socket now, or could be started.
        bool ServiceRuns() const;
        bool StartInProcess(ShareCallbacks callbacks);

        std::unique_ptr<ShareService> m_service;
#ifndef _WIN32
        std::unique_ptr<Desk::Client> m_desk;
#endif
        // Before the service goes: its requests hold the service's channels.
        std::unique_ptr<LlmApiServer> m_llmApi;
        ShareLock m_lock;
        std::shared_ptr<int> m_alive{std::make_shared<int>(0)};
    };
}
