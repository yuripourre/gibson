#include "Headless.h"

#include "DataPaths.h"
#include "GenProbes.h"
#include "Show.h"
#include "HeadlessCli.h"
#include "HostFiles.h"
#include "JobList.h"
#include "Names.h"
#include "UpdateCommands.h"
#include "UpdateInbox.h"

#include <glib-unix.h>
#include <glib/gstdio.h>

#include <algorithm>
#include <cctype>
#include <csignal>
#include <iostream>

namespace Gibson
{
    namespace
    {
        constexpr const char* ApplyScript = "update/apply-update.sh";
        constexpr const char* SourceFolderName = "src";
        constexpr const char* InstallLogName = "update.log";
        constexpr guint InstallPollSeconds = 2;
        constexpr gint64 InstallGiveUpSeconds = 45 * 60;
        constexpr size_t LoggedFingerprint = 12;

        void Log(const std::string& line)
        {
            std::cout << line << std::endl;
        }

        void LogError(const std::string& line)
        {
            std::cerr << line << std::endl;
        }

        double Now()
        {
            return static_cast<double>(g_get_monotonic_time()) / G_USEC_PER_SEC;
        }

        std::string Quoted(const std::string& name, size_t maxBytes = MaxPeerNameBytes)
        {
            return "“" + SanitizeText(name, maxBytes) + "”";
        }

        const char* OnOff(bool on)
        {
            return on ? "on" : "off";
        }

        std::string PolicyWord(UpdatePolicy policy)
        {
            switch (policy)
            {
            case UpdatePolicy::Auto:
                return "auto";
            case UpdatePolicy::Off:
                return "off";
            case UpdatePolicy::Ask:
                return "ask";
            }
            return "off";
        }

        gboolean OnTerminate(gpointer data)
        {
            g_main_loop_quit(static_cast<GMainLoop*>(data));
            // Kept until Run removes it, so a second signal is not left to the default handler.
            return G_SOURCE_CONTINUE;
        }
    }

    Headless::Headless(Config config)
        : m_config{std::move(config)}
        , m_services{LoadServiceCatalog(ServiceFolders(), HostFiles())}
    {
    }

    Headless::~Headless()
    {
        Stop();
    }

    int Headless::Run()
    {
        if (const int failed = Start(); failed != 0)
        {
            Stop();
            return failed;
        }
        m_loop = g_main_loop_new(nullptr, FALSE);
        const guint term = g_unix_signal_add(SIGTERM, OnTerminate, m_loop);
        const guint interrupt = g_unix_signal_add(SIGINT, OnTerminate, m_loop);
        g_main_loop_run(m_loop);
        g_source_remove(term);
        g_source_remove(interrupt);
        Log("stopping: saying goodbye to the other computers");
        Stop();
        g_main_loop_unref(m_loop);
        m_loop = nullptr;
        return 0;
    }

    int Headless::Start()
    {
        if (!m_config.sharing)
        {
            LogError("sharing=false in gibson.conf: headless Gibson is only for the other computers, so it has nothing to do.");
            return HeadlessConfigError;
        }
        m_settings = DefaultShareSettings();
        if (!m_lock.Take(m_settings.dataFolder))
        {
            LogError("another Gibson of this user is already sharing (the desktop?); trying again later");
            return HeadlessTryLater;
        }
        m_settings.shareFolder = m_config.share;
        m_settings.remoteCommands = m_config.remoteCommands;
        // "ask" asks the desktop attached (desk.sock); with none, the update is refused when it arrives.
        const UpdatePolicy policy = ParseUpdatePolicy(m_config.updates).value_or(UpdatePolicy::Ask);
        m_settings.updatePolicy = policy;
        m_settings.generate = m_config.generate;
        m_settings.genCommand = m_config.genCommand;
        m_settings.genTimeoutSeconds = m_config.genTimeout;
        m_settings.genMemoryMax = m_config.genMemoryMax;
        m_settings.genLimits.jobs = m_config.genJobs;
        m_settings.genLimits.resources = m_config.genResources;
        m_settings.genLimits.capabilities = m_config.genCapabilities;
        m_settings.genCapabilities = ProbedGenCapabilities(Config::GenCapabilitiesReader());
        m_settings.genEndedKept = [] { return Config::LoadGenEndedKept(); };
        m_settings.llmServe = m_config.llmServe;
        m_settings.llmBackend = m_config.llmBackend;
        m_settings.llmStreams = m_config.llmStreams;
        m_settings.hosts = [] { return Config::LoadHosts(); };
        m_settings.sshPort = static_cast<uint16_t>(m_config.sshPort);

        m_service = std::make_unique<ShareService>(m_settings, m_desk.Forwarding(Callbacks()));
        for (const ServiceSpec& spec : m_service->PluginServices())
        {
            m_services.Add(spec);
        }
        if (!m_service->Start())
        {
            m_service.reset();
            return HeadlessUnavailable;
        }
        // A logged-in session gives this process a display. Then the island grows a screen.
        m_service->SetHasDisplay(HasShowDisplay());
        // The model a desktop stands on this computer's prism, as it sent it.
        m_service->SetPrismMeshReader([this](const std::string& key) { return m_desk.PrismMesh(key); });
        // Started before anyone logged in (lingering), it has no display: the first desktop that attaches lends its own.
        m_desk.OnDisplay([this](const std::string& wayland, const std::string& x11) {
            if (HasShowDisplay() || !m_service)
            {
                return;
            }
            if (!wayland.empty())
            {
                g_setenv("WAYLAND_DISPLAY", wayland.c_str(), TRUE);
            }
            if (!x11.empty())
            {
                g_setenv("DISPLAY", x11.c_str(), TRUE);
            }
            Log("a desktop attached: pictures and videos paired computers show open on its display");
            m_service->SetHasDisplay(HasShowDisplay());
        });
        if (const std::string desk = Desk::SocketPath(); !m_desk.Start(desk, *m_service))
        {
            LogError("cannot listen on " + desk + ": a desktop cannot attach to this service");
        }
        const std::string socket = ControlSocketPath();
        if (!m_control.Start(socket, [this](const ControlRequest& request) { return Answer(request); }))
        {
            LogError("cannot listen on " + socket + ": gibson pair will not reach this one");
        }
        if (m_config.llmApi)
        {
            m_llmApi = StartLlmEndpoint(*m_service, static_cast<uint16_t>(m_config.llmApiPort));
            if (m_llmApi)
            {
                Log("LLM endpoint http://127.0.0.1:" + std::to_string(m_llmApi->Port()) + "/v1");
            }
        }
        // Sampled only while a paired computer watches; nothing else looks.
        m_monitor.Start([this](const SystemSnapshot& snapshot) {
            if (m_service)
            {
                m_stats.Publish(*m_service, snapshot, m_services, !m_config.lowPower);
            }
        });
        m_monitor.SetRunning(m_service->BeingWatched());

        Log("headless Gibson: " + Quoted(m_service->SelfName()) + ", fingerprint " + m_service->Fingerprint());
        Log("reached over ssh (port " + std::to_string(m_settings.sshPort) + ", as this user); shared folder " + m_settings.shareFolder);
        Log(std::string("remote commands ") + OnOff(m_settings.remoteCommands) + ", generation jobs " + OnOff(m_settings.generate) +
            (m_settings.generate && !m_settings.genCommand.empty() ? " (" + m_settings.genCommand + ")" : "") + ", updates " +
            PolicyWord(m_settings.updatePolicy));
        Log(std::string("language models served to paired computers ") + OnOff(m_settings.llmServe) +
            (m_settings.llmServe ? " (" + m_settings.llmBackend + ")" : ""));
        if (policy == UpdatePolicy::Ask)
        {
            Log("updates=ask: the desktop asks its user; with no desktop attached they are refused. Set updates=auto in gibson.conf to let paired "
                "computers update this one unasked.");
        }
        OnPeers(m_service->Peers());
        WatchConfig();
        ServeWeb();
        return 0;
    }

    void Headless::Stop()
    {
        if (m_installTimer != 0)
        {
            g_source_remove(m_installTimer);
            m_installTimer = 0;
        }
        if (m_configMonitor != nullptr)
        {
            g_file_monitor_cancel(m_configMonitor);
            g_clear_object(&m_configMonitor);
        }
        if (m_webRetry != 0)
        {
            g_source_remove(m_webRetry);
            m_webRetry = 0;
        }
        m_web.Stop();
        m_control.Stop();
        m_desk.Stop();
        m_monitor.SetRunning(false);
        m_llmApi.reset();
        m_service.reset();
        m_lock.Release();
    }

    ShareCallbacks Headless::Callbacks()
    {
        ShareCallbacks callbacks;
        callbacks.peersChanged = [this](std::vector<PeerView> peers) { OnPeers(peers); };
        callbacks.received = [](const std::string& sender, int count, const std::string& folder) {
            Log(Quoted(sender) + " sent " + (count == 1 ? std::string("1 file") : std::to_string(count) + " files") + " into " + folder);
        };
        callbacks.watchedChanged = [this](bool watched) {
            Log(watched ? "a paired computer is watching: sending live stats" : "nobody is watching: live stats paused");
            m_monitor.SetRunning(watched);
        };
        callbacks.remoteRun = [](const std::string& sender, const std::string& name) {
            Log(Quoted(sender) + " is running " + (name.empty() ? std::string("a terminal") : Quoted(name, MaxNameBytes)) + " here");
        };
        callbacks.updateReceived = [this](const std::string& sender, const std::string& archive, bool needsApproval) {
            OnUpdate(sender, archive, needsApproval);
        };
        callbacks.generating = [](const std::string&, const std::string& sender, const std::string& label) {
            Log("generating " + Quoted(label, MaxNameBytes) + " for " + Quoted(sender));
        };
        callbacks.genEnded = [](const std::string&, const std::string& sender, const std::string& label, const std::string& outcome) {
            Log(Quoted(label, MaxNameBytes) + " for " + Quoted(sender) + " ended: " + SanitizeText(outcome, MaxNameBytes));
        };
        callbacks.prismSet = [](const std::string& sender, const std::string&, const std::vector<uint8_t>&) {
            Log(Quoted(sender) + " set a model on this computer's prism");
        };
        return callbacks;
    }

    void Headless::WatchConfig()
    {
        g_autofree char* path = g_build_filename(g_get_user_config_dir(), "gibson", "gibson.conf", nullptr);
        g_autoptr(GFile) file = g_file_new_for_path(path);
        m_configMonitor = g_file_monitor_file(file, G_FILE_MONITOR_NONE, nullptr, nullptr);
        if (m_configMonitor == nullptr)
        {
            return;
        }
        g_signal_connect(m_configMonitor, "changed", G_CALLBACK(+[](GFileMonitor*, GFile*, GFile*, GFileMonitorEvent, gpointer data) {
            auto* self = static_cast<Headless*>(data);
            const Config now = Config::Load();
            self->m_config.headlessOnly = now.headlessOnly;
            self->m_config.webTerminals = now.webTerminals;
            self->m_config.webPort = now.webPort;
            self->ServeWeb();
        }),
            this);
    }

    void Headless::ServeWeb()
    {
        if (!m_config.webTerminals)
        {
            WebHost::Forget();
        }
        const bool wanted = m_service && m_config.headlessOnly && m_config.webTerminals && WebHost::Available();
        // A changed port starts them again on the new one.
        if (m_web.Port() != 0 && (!wanted || m_web.Port() != m_config.webPort))
        {
            m_web.Stop();
            m_service->SetLocalWebPort(0);
            Log("web terminals off");
        }
        if (!wanted || m_web.Port() != 0)
        {
            return;
        }
        if (m_web.Start(static_cast<uint16_t>(m_config.webPort), m_config.share))
        {
            m_web.SetPeers(m_service->Peers());
            m_service->SetLocalWebPort(m_web.Port());
        }
        else if (m_webRetry == 0)
        {
            // The desktop that is closing may still hold the port.
            m_webRetry = g_timeout_add_seconds(5, RetryWeb, this);
        }
    }

    gboolean Headless::RetryWeb(gpointer data)
    {
        auto* self = static_cast<Headless*>(data);
        self->m_webRetry = 0;
        self->ServeWeb();
        return G_SOURCE_REMOVE;
    }

    void Headless::OnPeers(const std::vector<PeerView>& peers)
    {
        m_web.SetPeers(peers);
        for (const std::string& line : PeerChanges(m_peers, peers))
        {
            Log(line);
        }
    }

    ControlAnswer Headless::Answer(const ControlRequest& request)
    {
        if (!m_service)
        {
            return {false, "Sharing is not running.", {}};
        }
        switch (request.verb)
        {
        case ControlVerb::Status:
            return Status();
        case ControlVerb::Pair:
            return PairWith(request.computer);
        case ControlVerb::Jobs:
        {
            ControlAnswer answer{true, {}, {}};
            for (const JobRow& row : JobRows(m_service->Peers()))
            {
                answer.lines.push_back(JobLine(row));
            }
            return answer;
        }
        }
        return {false, "Not a request headless Gibson knows.", {}};
    }

    ControlAnswer Headless::Status()
    {
        ControlAnswer answer{true, {}, {}};
        answer.lines.push_back("name: " + SanitizeText(m_service->SelfName(), MaxPeerNameBytes));
        answer.lines.push_back("fingerprint: " + m_service->Fingerprint());
        answer.lines.push_back("ssh port: " + std::to_string(m_settings.sshPort));
        answer.lines.push_back("shared folder: " + m_settings.shareFolder);
        answer.lines.push_back(std::string("remote commands: ") + OnOff(m_service->RemoteCommands()));
        answer.lines.push_back(std::string("generation jobs: ") + OnOff(m_settings.generate) +
                               (m_settings.generate && !m_settings.genCommand.empty() ? " (" + m_settings.genCommand + ")" : ""));
        answer.lines.push_back("updates: " + PolicyWord(m_settings.updatePolicy));
        answer.lines.push_back(std::string("watched: ") + (m_service->BeingWatched() ? "yes" : "no"));
        std::string paired;
        for (const PeerView& peer : m_service->Peers())
        {
            if (!peer.self && peer.paired)
            {
                paired += (paired.empty() ? "" : ", ") + SanitizeText(peer.name, MaxPeerNameBytes) + " (" + PeerStateWord(peer.state) + ")";
            }
        }
        answer.lines.push_back("paired: " + (paired.empty() ? std::string("none yet") : paired));
        return answer;
    }

    ControlAnswer Headless::PairWith(const std::string& computer)
    {
        // The door the name says (as the log shows it), or an id that starts so.
        std::string lowered = computer;
        std::transform(lowered.begin(), lowered.end(), lowered.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        std::vector<PeerView> matches;
        for (const PeerView& peer : m_service->Peers())
        {
            std::string name = SanitizeText(peer.name, MaxPeerNameBytes);
            std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (!peer.self && !peer.paired && (name == lowered || peer.fingerprint.rfind(lowered, 0) == 0))
            {
                matches.push_back(peer);
            }
        }
        if (matches.empty())
        {
            return {false, "No computer called " + Quoted(computer) + " is heard on the network that is not paired yet (gibson status lists them).", {}};
        }
        if (matches.size() > 1)
        {
            return {false, "More than one computer answers to " + Quoted(computer) + "; give more of its id.", {}};
        }
        const std::string name = SanitizeText(matches[0].name, MaxPeerNameBytes);
        m_service->Pair(matches[0].fingerprint, [name](const PairProgress& progress) {
            if (!progress.finished)
            {
                return;
            }
            Log(progress.accepted ? "paired with " + Quoted(name) : "not paired with " + Quoted(name) + ": " + SanitizeText(progress.error, MaxNameBytes));
        });
        return {true, {}, {"Logging in to " + Quoted(name) + " over ssh; the log says how it went."}};
    }

    void Headless::OnUpdate(const std::string& sender, const std::string& archive, bool needsApproval)
    {
        if (needsApproval)
        {
            // No desktop is attached to ask (the desk link asks one that is): never build unasked.
            Log("an update from " + Quoted(sender) + " needs someone to approve it, and no desktop is open here; refused");
            g_unlink(archive.c_str());
            return;
        }
        ApplyUpdate(SanitizeText(sender, MaxPeerNameBytes), archive);
    }

    void Headless::ApplyUpdate(const std::string& sender, const std::string& archive)
    {
        const std::string script = ShareDataFile(ApplyScript);
        if (script.empty() || !g_file_test(archive.c_str(), G_FILE_TEST_IS_REGULAR))
        {
            Log("cannot update Gibson: the update or its installer is missing here (run make install-headless once)");
            return;
        }
        const std::string source = m_settings.updateFolder + "/" + SourceFolderName;
        const std::string unit = "gibson-update-" + std::to_string(g_get_real_time() / G_USEC_PER_SEC);
        g_autofree char* systemdRun = g_find_program_in_path("systemd-run");
        std::vector<std::string> command = ApplyCommand(script, archive, source, sender, unit, systemdRun != nullptr);
        std::vector<char*> raw;
        for (std::string& part : command)
        {
            raw.push_back(part.data());
        }
        raw.push_back(nullptr);
        // What the installer adds to its log from now on says how it went.
        m_installLog = m_settings.updateFolder + "/" + InstallLogName;
        gint64 offset = 0;
        if (GStatBuf info{}; g_stat(m_installLog.c_str(), &info) == 0)
        {
            offset = info.st_size;
        }
        g_autoptr(GError) error = nullptr;
        const GSpawnFlags flags = static_cast<GSpawnFlags>(G_SPAWN_SEARCH_PATH | G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL);
        if (!g_spawn_async(nullptr, raw.data(), nullptr, flags, nullptr, nullptr, nullptr, &error))
        {
            Log(std::string("cannot update Gibson: ") + (error ? error->message : "could not start the installer"));
            return;
        }
        Log("updating Gibson to the version from " + sender + "; the log is " + m_installLog + ", and the service restarts when it is built");
        WatchInstall(sender, offset);
    }

    void Headless::WatchInstall(const std::string& sender, gint64 logOffset)
    {
        if (!m_service)
        {
            return;
        }
        m_service->SetLocalUpdate("Updating Gibson (from " + sender + ")");
        m_installOffset = logOffset;
        m_installStarted = g_get_monotonic_time();
        if (m_installTimer != 0)
        {
            g_source_remove(m_installTimer);
        }
        m_installTimer = g_timeout_add_seconds(InstallPollSeconds, &Headless::PollInstall, this);
    }

    gboolean Headless::PollInstall(gpointer data)
    {
        auto* self = static_cast<Headless*>(data);
        g_autofree char* text = nullptr;
        gsize size = 0;
        const bool ended = g_file_get_contents(self->m_installLog.c_str(), &text, &size, nullptr) && static_cast<gint64>(size) > self->m_installOffset &&
                           InstallLogEnded(std::string(text + self->m_installOffset, size - static_cast<gsize>(self->m_installOffset)));
        const bool tooLong = g_get_monotonic_time() - self->m_installStarted > InstallGiveUpSeconds * G_USEC_PER_SEC;
        if (!ended && !tooLong)
        {
            return G_SOURCE_CONTINUE;
        }
        // A build that worked restarts this service before this is seen; one that failed ends here.
        Log(ended ? "the update ended without restarting Gibson (it failed: see " + self->m_installLog + ")"
                  : "the update is taking too long; no longer shown as a worker");
        if (self->m_service)
        {
            self->m_service->SetLocalUpdate("");
        }
        self->m_installTimer = 0;
        return G_SOURCE_REMOVE;
    }
}
