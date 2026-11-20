#pragma once

#include "AppContext.h"
#include "PeerDirectory.h"
#include "ShareHost.h"
#include "ShareNotifier.h"
#include "actions/ActionRegistry.h"

#include <set>
#include <string>

namespace Gibson
{
    // Updating Gibson over the paired link, from the menu of a computer's door:
    //
    //   peer-update   packs the source tree this Gibson was built from and sends
    //                 it; that computer keeps it until its user says to build it
    //                 (or at once, when it has `updates=auto`), then builds it,
    //                 installs it, and restarts on it.
    class UpdateActions
    {
    public:
        UpdateActions(AppContext& app, ShareHost& host, const PeerDirectory& peers, ShareNotifier& notifier);

        // Sends this Gibson to the computer behind a door.
        void Push(const std::string& uri);
        // A paired computer sent a new Gibson (kept in `archive`).
        void OnReceived(const std::string& sender, const std::string& archive, bool needsApproval);

        // peer-update.
        void Register(ActionRegistry& actions);

    private:
        void Send(const std::string& fingerprint, const std::string& name, const std::string& archive);
        void Finish(const std::string& fingerprint, const std::string& name, const std::string& archive, bool ok, const std::string& error);
        // Builds and installs what arrived, in the background, and restarts.
        void Apply(const std::string& sender, const std::string& archive);
        // Shows the install as a blue worker until the installer's log says it ended (or too long passes).
        void WatchInstall(const std::string& sender, goffset logOffset);
        bool InstallEnded(goffset logOffset) const;

        AppContext& m_app;
        ShareHost& m_host;
        const PeerDirectory& m_peers;
        ShareNotifier& m_notifier;
        // Computers an update is being made or sent to.
        std::set<std::string> m_busy;
        // The install being watched: when it began (monotonic µs), and the timer that polls its log.
        gint64 m_installStarted{};
        guint m_installTimer{};
    };
}
