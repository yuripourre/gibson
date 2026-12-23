#pragma once

// The browser terminals' server with what it serves besides them (the computers around and
// the shared folder), and the file that says how to sign in (WebSignIn.h). The desktop runs it,
// and the service does while there is no desktop. POSIX only.

#include "Peer.h"
#include "WebSignIn.h"

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace Gibson
{
    class WebAuth;
    class WebServer;
    class WebWindowFeed;

    class WebHost
    {
    public:
        WebHost();
        ~WebHost();
        WebHost(const WebHost&) = delete;
        WebHost& operator=(const WebHost&) = delete;

        // tmux is installed.
        static bool Available();
        // `shareFolder` is the one sharing uses (config share=), whose files the page offers.
        // False when it cannot (no certificate, port taken). `windows` (the desktop's) may be null.
        bool Start(uint16_t port, const std::string& shareFolder, WebWindowFeed* windows = nullptr);
        // Stops and removes the sign-in file.
        void Stop();
        // A new PIN and key from the next start, and every phone signed out: for when the
        // user turns the browser terminals off (not for the desktop handing over to the service).
        static void Forget();
        // The port listened on, 0 when off.
        uint16_t Port() const;
        // While on.
        const WebSignIn& SignIn() const { return m_signIn; }
        // The computers around, for the home page (this one and the paired ones).
        void SetPeers(const std::vector<PeerView>& peers);

    private:
        void InstallFiles(const std::string& folder);

        std::unique_ptr<WebAuth> m_auth;
        std::unique_ptr<WebServer> m_server;
        std::vector<PeerView> m_lastPeers;
        WebSignIn m_signIn;
    };
}
