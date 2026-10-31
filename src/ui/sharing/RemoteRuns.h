#pragma once

#include "AppContext.h"
#include "PeerDirectory.h"
#include "RemoteSessions.h"
#include "ShareHost.h"
#include "ShareNotifier.h"
#include "actions/ActionRegistry.h"

#include <string>
#include <vector>

namespace Gibson
{
    // The slots of "Run on <computer>" in a menu: one action each, since a
    // menu item names its action up front ("run-on-0", "run-on-1"...).
    constexpr size_t MaxRunTargets = 8;

    // Running commands on other computers: a command object of ours, one they
    // share, or their interactive shell. Says why when it cannot.
    class RemoteRuns
    {
    public:
        RemoteRuns(AppContext& app, ShareHost& host, const PeerDirectory& peers, ShareNotifier& notifier);

        struct Target
        {
            std::string fingerprint;
            std::string name;
        };
        // The computers a command can run on right now: paired and reachable, by name.
        std::vector<Target> Targets() const;

        // A command object of ours, on that computer.
        void RunCommand(const std::string& fingerprint, const std::string& objectId);
        // A command that computer shares (its id, name, command and folder).
        void RunShared(const std::string& fingerprint, const std::string& commandId, const std::string& name, const std::string& command,
            const std::string& cwd);
        // A command shown by another computer, by its gibson-run:// uri; false when it is gone.
        bool RunSharedUri(const std::string& uri);
        // Its command line, for the hover card ("" when unknown).
        std::string SharedCommandText(const std::string& uri) const;
        // Their interactive shell.
        void OpenTerminal(const std::string& fingerprint);

        // run-on-0 ... run-on-7, peer-terminal.
        void Register(ActionRegistry& actions);
        // Before the service goes.
        void CloseAll() { m_sessions.CloseAll(); }

    private:
        const PeerCommand* FindShared(const std::string& uri, std::string& fingerprint) const;
        void Run(const std::string& fingerprint, const std::string& key, ExecRequest request);

        AppContext& m_app;
        ShareHost& m_host;
        const PeerDirectory& m_peers;
        ShareNotifier& m_notifier;
        RemoteSessions m_sessions;
    };
}
