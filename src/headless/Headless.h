#pragma once

// Gibson with no screen: the ShareService and what feeds it, on a plain GLib
// main loop. It is found on the network, is reached over ssh (and pairs with
// `gibson pair <computer>`), sends its live stats to the computers
// watching it, and does for paired computers what gibson.conf allows: remote
// commands, generation jobs, updates (updates=auto only: there is nobody to
// ask) and the shared folder. Everything it would have shown goes to stdout,
// which systemd puts in the journal.

#include "Config.h"
#include "LlmEndpoint.h"
#include "ControlServer.h"
#include "DeskServer.h"
#include "PeerLog.h"
#include "SelfStats.h"
#include "ServiceCatalog.h"
#include "ShareService.h"
#include "ShareSetup.h"
#include "SystemMonitor.h"
#include "WebHost.h"

#include <gio/gio.h>
#include <glib.h>

#include <memory>
#include <string>

namespace Gibson
{
    class Headless
    {
    public:
        explicit Headless(Config config);
        ~Headless();
        Headless(const Headless&) = delete;
        Headless& operator=(const Headless&) = delete;

        // Starts everything and runs until SIGTERM or SIGINT; the exit code.
        int Run();

    private:
        // 0 when running; otherwise the exit code.
        int Start();
        void Stop();
        ShareCallbacks Callbacks();
        ControlAnswer Answer(const ControlRequest& request);
        ControlAnswer Status();
        ControlAnswer PairWith(const std::string& computer);

        void OnPeers(const std::vector<PeerView>& peers);
        // The browser terminals, while there is no desktop to serve them (headless-only and
        // web-terminals): starts or stops them as gibson.conf says now.
        void ServeWeb();
        void WatchConfig();
        static gboolean RetryWeb(gpointer data);
        void OnUpdate(const std::string& sender, const std::string& archive, bool needsApproval);
        // Builds and installs what arrived, in the background; the installer restarts this service.
        void ApplyUpdate(const std::string& sender, const std::string& archive);
        void WatchInstall(const std::string& sender, gint64 logOffset);
        static gboolean PollInstall(gpointer data);

        Config m_config;
        ShareSettings m_settings;
        ServiceCatalog m_services;
        ShareLock m_lock;
        // The desktops of this user, as shells over this service (DeskWire.h). Stops before the service.
        Desk::Server m_desk;
        std::unique_ptr<ShareService> m_service;
        // Before the service goes: its requests hold the service's channels.
        std::unique_ptr<LlmApiServer> m_llmApi;
        SystemMonitor m_monitor;
        SelfStatsFeed m_stats;
        PeerMarks m_peers;
        ControlServer m_control;
        WebHost m_web;
        GFileMonitor* m_configMonitor{};
        guint m_webRetry{};
        GMainLoop* m_loop{};
        // The install being shown as a worker: its log, from where it was, and when it began.
        std::string m_installLog;
        gint64 m_installOffset{};
        gint64 m_installStarted{};
        guint m_installTimer{};
    };
}
