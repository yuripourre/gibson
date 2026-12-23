#pragma once

// Serves the terminal page on the local network, over https only (a plain
// http:// request is sent to the https:// address). A browser logs in with the
// PIN and reads: the computers and jobs, the shared folder, the terminal windows'
// pictures and the output of the tmux sessions of Gibson's commands. Nothing
// here runs a command or sends input to one. Needs the main loop running.

#include "WebAuth.h"
#include "WebWindowFeed.h"

#include <gio/gio.h>

#include <atomic>
#include <condition_variable>
#include <functional>
#include <map>
#include <mutex>
#include <string>

namespace Gibson
{
    constexpr int MaxWebConnections = 16;
    constexpr int MaxWebConnectionsPerAddress = 8;

    // Whether a browser at `address` (as text) is on a local network, the only
    // place the page is for: loopback, link-local, the private IPv4 ranges, the
    // shared range VPNs such as Tailscale use (100.64.0.0/10), IPv6 unique local
    // addresses (fc00::/7), and the IPv4-mapped forms of those. The server listens on
    // every interface, so a global address (public IPv6 above all) is refused here.
    bool OnLocalNetwork(const std::string& address);

    // List a folder of the shared folder (`path` is relative, "" its top): fills `json`
    // on success, or `error` on failure.
    using WebFileListFn = std::function<bool(const std::string& path, std::string& json, std::string& error)>;
    // Open a file of it for reading: a descriptor the server closes, and its size; -1 with `error`.
    using WebFileOpenFn = std::function<int(const std::string& path, uint64_t& size, std::string& error)>;

    class WebServer
    {
    public:
        explicit WebServer(WebAuth& auth)
            : m_auth{auth}
        {
        }
        ~WebServer();
        WebServer(const WebServer&) = delete;
        WebServer& operator=(const WebServer&) = delete;

        // The certificate (with its key) the page is served with. Set before Start;
        // Start refuses without one.
        void SetCertificate(GTlsCertificate* certificate);
        // Listens on `preferred`, or on any free port when that is taken; returns the port, or 0.
        uint16_t Start(uint16_t preferred);
        void Stop();
        uint16_t Port() const { return m_port; }
        // Where the terminal windows' pictures come from (null: none are offered). Set
        // before Start; it must outlive the server.
        void SetWindowFeed(WebWindowFeed* feed) { m_feed = feed; }
        // The computers and jobs shown on the home page. Empty until the app publishes.
        void SetPeersJson(std::string json);
        // How the page lists and downloads the shared folder (null: those routes 404).
        void SetFiles(WebFileListFn list, WebFileOpenFn open);

    private:
        static gboolean OnRun(GThreadedSocketService* service, GSocketConnection* connection, GObject* source, gpointer data);
        void Serve(GSocketConnection* connection, const std::string& address);
        bool Enter(const std::string& address);
        void Leave(const std::string& address);

        WebAuth& m_auth;
        WebWindowFeed* m_feed{};
        std::mutex m_peersMutex;
        std::string m_peersJson{"{\"peers\":[]}"};
        std::mutex m_filesMutex;
        WebFileListFn m_listFiles;
        WebFileOpenFn m_openFile;
        GTlsCertificate* m_certificate{};
        GSocketService* m_service{};
        uint16_t m_port{};
        std::atomic<bool> m_stopping{false};
        std::mutex m_mutex;
        std::condition_variable m_idle;
        std::map<std::string, int> m_perAddress;
        int m_total{};
    };
}
