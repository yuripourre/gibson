#pragma once

#include "AppContext.h"
#include "AttachWire.h"
#include "PeerDirectory.h"
#include "ShareHost.h"

#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace Gibson
{
    // Commands running on other computers, shown in a terminal here.
    //
    //   terminal window: gibson-attach <socket> <-> RemoteSessions <-> TLS stream <-> the other computer's pty
    //
    // The terminal runs through CommandRunner like any command object, so its
    // state and exit code show the usual way; the bridge program only talks to a
    // socket that no other user can open, and the keys stay in the service.
    class RemoteSessions
    {
    public:
        RemoteSessions(AppContext& app, ShareHost& host, const PeerDirectory& peers);
        ~RemoteSessions();
        RemoteSessions(const RemoteSessions&) = delete;
        RemoteSessions& operator=(const RemoteSessions&) = delete;

        // Runs `request` on a paired computer. `id` is what CommandRunner tracks it as;
        // `failed` gets the reason on the main thread when it cannot start.
        void Run(const std::string& fingerprint, const std::string& id, ExecRequest request, std::function<void(const std::string&)> failed);

        // Ends every session and waits for its threads. Before the service goes.
        void CloseAll();

    private:
        struct Session;

        void Start(const std::string& fingerprint, const std::string& id, const std::string& name, std::shared_ptr<ExecStream> stream,
            const std::function<void(const std::string&)>& failed);
        static void Bridge(Session& session);
        void Reap();

        AppContext& m_app;
        ShareHost& m_host;
        const PeerDirectory& m_peers;
        std::vector<std::unique_ptr<Session>> m_sessions;
        unsigned m_counter{};
    };

    // The path of the bridge program: beside this executable, else on the PATH.
    std::string AttachProgramPath();
    // The shell command a terminal runs to attach to `socketPath`.
    std::string AttachCommand(const std::string& program, const std::string& socketPath);
}
