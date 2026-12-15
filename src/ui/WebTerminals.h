#pragma once

#include "AppContext.h"
#include "actions/ActionRegistry.h"

#include "OpenWindows.h"
#include "Peer.h"

#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace Gibson
{
    class WebAuth;
    class WebWindows;
    class WebServer;

    // Lets a browser on the network see and type into the terminals of the
    // commands run here (config web-terminals=true). Their commands then run in
    // tmux; a PIN, shown once when Gibson starts, is what the browser asks for.
    // Does nothing when off, when tmux is missing, and on Windows.
    class WebTerminals
    {
    public:
        explicit WebTerminals(AppContext& app);
        ~WebTerminals();
        WebTerminals(const WebTerminals&) = delete;
        WebTerminals& operator=(const WebTerminals&) = delete;

        // At startup: turns it on when the config says so.
        void Start();
        // Listening now.
        bool Active() const;
        // Can be turned on: tmux is installed, and this is not Windows.
        bool Available() const;
        // Turns it on or off from now on, also after a restart, and tells the PIN when it turns on.
        void Toggle();
        // A window with the QR code of the page, which signs in with the PIN; false when it is off.
        bool ShowQr();
        // The desktop's open windows, from the shell: the page lists the terminals among them (view only).
        void SetWindows(const std::vector<OpenWindow>& windows);
        // The computers around, for the home page (this one and the paired ones).
        void SetPeers(const std::vector<PeerView>& peers);
        // toggle-web-terminals and show-web-qr.
        void Register(ActionRegistry& actions);

    private:
        // False when it cannot (no tmux, port taken); `announce` also shows the address in a dialog.
        bool Enable(bool announce);
        void Disable();
        // Who may be dialled for Browse files (paired, online, not this computer).
        void RefreshDials(const std::vector<PeerView>& peers);
        void InstallFileBrowse();

        AppContext& m_app;
        std::unique_ptr<WebAuth> m_auth;
        std::unique_ptr<WebServer> m_server;
        std::unique_ptr<WebWindows> m_windows;
        std::vector<OpenWindow> m_lastWindows;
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
        // What a phone needs, while it is on: the addresses, and the page's address with the PIN.
        std::string m_where;
        std::string m_qrUrl;
        std::string m_pin;
        // The page's certificate, as a browser shows it (SHA-256, "AB:CD:…"), to check against.
        std::string m_fingerprint;
    };
}
