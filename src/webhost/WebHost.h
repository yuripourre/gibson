#pragma once

// The browser terminals' server with what it serves besides them (the computers around and
// their files), and the file that says how to sign in (WebSignIn.h). The desktop runs it,
// and the service does while there is no desktop. POSIX only.

#include "Peer.h"
#include "WebSignIn.h"

#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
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
        // False when it cannot (no certificate, port taken). `windows` (the desktop's) may be null.
        bool Start(uint16_t port, WebWindowFeed* windows = nullptr);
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
        // Who may be dialled for Browse files (paired, online, not this computer).
        void RefreshDials(const std::vector<PeerView>& peers);
        void InstallFileBrowse();

        std::unique_ptr<WebAuth> m_auth;
        std::unique_ptr<WebServer> m_server;
        std::vector<PeerView> m_lastPeers;
        struct PeerDial
        {
            std::string address;
            uint16_t port{};
            std::string user;
            std::string name;
        };
        std::mutex m_dialsMutex;
        std::map<std::string, PeerDial> m_dials;
        WebSignIn m_signIn;
    };
}
