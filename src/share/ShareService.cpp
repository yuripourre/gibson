#include "ShareService.h"

#include "DeviceName.h"
#include "Names.h"
#include "ShareClock.h"
#include "handlers/GenHandler.h"

#include <algorithm>
#include <chrono>
#include <future>
#include <iostream>
#include <thread>

namespace Gibson
{
    namespace
    {
        constexpr unsigned GoodbyeFlushMs = 400;
        constexpr unsigned GoodbyePollMs = 20;
        constexpr int MaxUnpairedPerAddress = 1;
        constexpr int MaxUnpairedPeers = 16;
        // A worker may be inside a connect handshake that nothing can interrupt.
        constexpr int WorkerWaitSeconds = HandshakeTimeoutSeconds + 1;
        // How long the local socket waits for the main loop to say who is paired.
        constexpr int ApiPeersWaitMs = 2000;
        // How long our list of workers is good for, before a computer that subscribes asks for it again.
        constexpr double WorkersFreshSeconds = 600;
        constexpr size_t MaxWorkerListBytes = 64 * 1024;
        // Our own figures redraw at most this often while the job reports progress.
        constexpr double GenRedrawSeconds = 1.0;
        // The log lines our own hover card shows.
        constexpr size_t OwnJobLines = 3;

        // The one worker of a gen-command that has no `workers` verb (`tm worker`): named after its program.
        PeerWorker LoneWorker(const std::string& command)
        {
            std::string first = command.substr(0, command.find(' '));
            first = first.substr(first.rfind('/') == std::string::npos ? 0 : first.rfind('/') + 1);
            PeerWorker worker;
            worker.name = ValidGenWorkerName(first) ? first : "worker";
            return worker;
        }
    }

    ShareService::ShareService(ShareSettings settings, ShareCallbacks callbacks)
        : m_settings{std::move(settings)}
        , m_callbacks{std::move(callbacks)}
        , m_exec{m_settings.remoteCommands, m_settings.commandScopes, [this](const std::string& peer, const std::string& name) { OnRemoteRun(peer, name); }}
        , m_updates{UpdateSettings{m_settings.updatePolicy, m_settings.updateFolder},
              [this](const std::string& peer, const std::string& archive) { OnUpdateArrived(peer, archive); }}
        , m_gen{m_settings.generate, m_settings.genCommand, m_settings.genTimeoutSeconds, m_settings.genFolder,
              [this](const std::string& peer, const std::string& label) { OnGenStarted(peer, label); },
              [this](const std::string& peer, const std::string& label, const std::string& outcome) { OnGenEnded(peer, label, outcome); },
              [this](const std::string& peer, const std::string& label, const GenProgress& progress) { OnGenProgress(peer, label, progress); },
              [this](const std::string& peer, const std::string& label, const std::string& worker) { OnGenWorker(peer, label, worker); },
              [this](int queued) { OnGenQueue(queued); }}
        , m_jobs{m_gen, m_settings.genJobsFolder}
        , m_client{m_identity, m_channels}
        , m_book{m_settings.peersFile}
        , m_pairing{m_pool, m_book, m_client, m_identity, m_selfName,
              Pairing::Hooks{m_callbacks.askPairing, [this](const std::string& fingerprint, const std::string& name) { OnPaired(fingerprint, name); }}}
        , m_stats{m_links, [this](bool watched) {
            if (m_callbacks.watchedChanged)
            {
                m_callbacks.watchedChanged(watched);
            }
        }}
        , m_cache{m_settings.cacheFolder}
        , m_sends{m_pool, m_client, [this](const std::string& fingerprint, const SendStatus& status, bool idle) {
            OnSendStatus(fingerprint, status, idle);
        }}
        , m_folder{[this](uint32_t generation) { m_links.SendAll({"GENERATION", std::to_string(generation)}); }}
        , m_sleep{[this](bool starting) { OnSleep(starting); }}
        , m_discovery{[this](const Beacon& beacon, uint32_t address) { HandleBeacon(beacon, address); }}
        , m_controlServices{m_pool, m_links, m_stats, m_sends, MakePeerEvents()}
        , m_linkManager{m_controlServices, m_protocol.control, m_client, m_identity, m_folder}
        , m_bulkServer{m_protocol.bulk, BulkServices{m_fs, m_book, m_folder, m_exec, m_sharedCommands, m_updates, m_gen, m_jobs}, m_pool, [this](const BulkReceipt& receipt) { OnBulkReceived(receipt); }}
    {
        MakeBuiltinProtocol(m_protocol, ProtocolParts{m_selfName, m_pairing, m_linkManager, m_bulkServer});
        AddPlugin(MakeExecPlugin());
        AddPlugin(MakeUpdatePlugin());
        AddPlugin(MakeGenPlugin());
    }

    void ShareService::AddPlugin(std::unique_ptr<Plugin> plugin)
    {
        PluginHost host{m_protocol, m_pluginServices};
        plugin->Contribute(host);
        m_plugins.push_back(std::move(plugin));
    }

    ShareService::~ShareService()
    {
        // Its thread reports through m_pool, which goes before it. The detached jobs themselves run on.
        m_jobs.Stop();
        if (!m_running)
        {
            return;
        }
        // Its thread waits on the main loop, which is ours: stop it first.
        m_api.Stop();
        SayGoodbye(false);
        m_pool.Close();
        if (m_dialTimer != 0)
        {
            g_source_remove(m_dialTimer);
        }
        SaveBook();
        m_listener.Stop();
        m_channels.CloseAll();
        m_pool.Wait(WorkerWaitSeconds);
    }

    bool ShareService::Start()
    {
        if (!g_tls_backend_supports_tls(g_tls_backend_get_default()))
        {
            std::cerr << "sharing is off: no TLS support (install glib-networking)" << std::endl;
            return false;
        }
        if (!m_fs.Open(m_settings.shareFolder))
        {
            std::cerr << "sharing is off: " << m_settings.shareFolder << " is not a folder" << std::endl;
            return false;
        }
        if (!m_identity.LoadOrCreate(m_settings.dataFolder + "/identity"))
        {
            std::cerr << "sharing is off: cannot make this machine's identity" << std::endl;
            return false;
        }
        m_fs.SweepPartials();
        m_cache.Reset();
        // Job folders a crash left behind.
        RemoveTree(m_settings.genFolder);

        m_book.Load();
        m_selfName = DeviceName();
        m_table.SetSelf(m_identity.Fingerprint());
        m_table.SetLimits(m_settings.testMode ? MaxUnpairedPeers : MaxUnpairedPerAddress, MaxUnpairedPeers);
        const double now = Now();
        for (const KnownPeer& peer : m_book.Paired())
        {
            m_table.Remember(peer, now);
        }

        m_port = m_listener.Start(m_identity, [this](Channel& channel, const std::string& address) {
            WorkerScope scope(m_pool);
            HandleConnection(channel, address);
        });
        if (m_port == 0)
        {
            std::cerr << "sharing is off: cannot listen" << std::endl;
            return false;
        }
        m_running = true;
        m_discovery.Start({m_identity.Fingerprint(), m_selfName, m_port, m_settings.testMode, m_settings.beaconPort});
        m_dialTimer = g_timeout_add(DialTickMs, [](gpointer data) -> gboolean {
            static_cast<ShareService*>(data)->DialTick();
            return G_SOURCE_CONTINUE;
        }, this);
        m_sleep.Start();
        m_folder.Start(m_settings.shareFolder);
        if (!m_settings.apiSocket.empty() && !m_api.Start(m_settings.apiSocket, [this] { return ApiPeers(); }))
        {
            std::cerr << "sharing: cannot open " << m_settings.apiSocket << " (gibson-gen will not find the paired computers)" << std::endl;
        }
        RefreshLocalWorkers();
        // Detached jobs that ran on while Gibson was away, and the line of those still waiting.
        m_jobs.Start();
        std::cout << "sharing " << m_settings.shareFolder << " as \"" << m_selfName << "\" on port " << m_port << std::endl;
        Publish();
        return true;
    }

    std::vector<PeerView> ShareService::Peers() const
    {
        std::vector<PeerView> views;
        if (!m_running)
        {
            return views;
        }
        PeerView self;
        self.fingerprint = m_identity.Fingerprint();
        self.name = m_selfName;
        self.state = PeerState::Online;
        self.self = true;
        self.paired = true;
        self.workers = m_localWorkers;
        if (m_localGen.running)
        {
            self.gen = m_localGen;
            self.gen.queued = m_localQueued;
            self.gen.elapsed = std::max(0.0, Now() - m_localGenStarted);
            std::vector<std::string> lines = m_gen.job->Snapshot().lines;
            const size_t keep = std::min(lines.size(), OwnJobLines);
            self.gen.lines.assign(lines.end() - static_cast<std::ptrdiff_t>(keep), lines.end());
        }
        views.push_back(std::move(self));
        for (PeerView& view : m_table.Views())
        {
            const auto progress = m_progress.find(view.fingerprint);
            if (progress != m_progress.end())
            {
                view.progress = progress->second.fraction;
                view.progressNote = progress->second.current;
                view.filesDone = progress->second.filesDone;
                view.filesTotal = progress->second.filesTotal;
                view.queued = progress->second.queued;
                view.waiting = progress->second.waiting;
            }
            const auto gen = m_genJobs.find(view.fingerprint);
            if (gen != m_genJobs.end())
            {
                view.gen = gen->second.job;
                view.gen.elapsed += std::max(0.0, Now() - gen->second.at);
            }
            const auto commands = m_peerCommands.find(view.fingerprint);
            if (commands != m_peerCommands.end() && view.paired)
            {
                view.commands = commands->second;
            }
            const auto workers = m_peerWorkers.find(view.fingerprint);
            if (workers != m_peerWorkers.end() && view.paired)
            {
                view.workers = workers->second;
            }
            views.push_back(std::move(view));
        }
        return views;
    }

    bool ShareService::IsPaired(const std::string& fingerprint) const
    {
        return m_table.Paired(fingerprint);
    }

    void ShareService::Publish()
    {
        if (m_callbacks.peersChanged)
        {
            m_callbacks.peersChanged(Peers());
        }
    }

    void ShareService::OnSendStatus(const std::string& fingerprint, const SendStatus& status, bool idle)
    {
        if (idle)
        {
            m_progress.erase(fingerprint);
        }
        else
        {
            m_progress[fingerprint] = status;
        }
        Publish();
    }

    void ShareService::OnPaired(const std::string& fingerprint, const std::string& name)
    {
        m_table.MarkPaired(fingerprint, name, Now());
        Publish();
        DialTick();
    }

    // ---- Hearing others ----

    void ShareService::HandleBeacon(const Beacon& beacon, uint32_t address)
    {
        if (m_book.IsBlocked(beacon.fingerprint))
        {
            return;
        }
        const bool known = m_table.Knows(beacon.fingerprint);
        const bool changed = m_table.OnBeacon(beacon, address, Now());
        if (beacon.query && !known && !beacon.goodbye)
        {
            m_discovery.AnswerQuery(beacon.fingerprint, address);
        }
        if (changed)
        {
            Publish();
        }
        for (const std::string& fingerprint : m_table.DialCandidates(Now()))
        {
            Dial(fingerprint);
        }
    }

    void ShareService::OnSleep(bool starting)
    {
        if (starting)
        {
            SayGoodbye(true);
            return;
        }
        m_discovery.Reannounce();
    }

    // ---- Connections to paired machines ----

    void ShareService::DialTick()
    {
        if (m_table.Tick(Now()))
        {
            Publish();
        }
        for (const std::string& fingerprint : m_table.DialCandidates(Now()))
        {
            Dial(fingerprint);
        }
    }

    void ShareService::Dial(const std::string& fingerprint)
    {
        std::string address;
        uint16_t port = 0;
        if (!m_table.Where(fingerprint, address, port))
        {
            return;
        }
        m_table.OnDialStarted(fingerprint);
        m_linkManager.Dial(fingerprint, address, port, [this, fingerprint] {
            if (m_table.OnDialFailed(fingerprint, Now()))
            {
                Publish();
            }
        });
    }

    PeerEvents ShareService::MakePeerEvents()
    {
        PeerEvents events;
        events.linkUp = [this](const std::string& fingerprint) {
            if (m_table.OnLinkUp(fingerprint, Now()))
            {
                Publish();
            }
            RefreshCommands(fingerprint);
        };
        events.linkDown = [this](const std::string& fingerprint) {
            const bool hadJob = m_genJobs.erase(fingerprint) > 0;
            if (m_table.OnLinkDown(fingerprint, Now()) || hadJob)
            {
                Publish();
            }
            m_stats.CheckWatched();
        };
        events.shareChanged = [this](const std::string& fingerprint) {
            RefreshCommands(fingerprint);
            if (m_callbacks.shareChanged)
            {
                m_callbacks.shareChanged(fingerprint);
            }
        };
        events.stats = [this](const std::string& fingerprint, const PeerStats& stats) {
            if (m_table.OnStats(fingerprint, stats, Now()))
            {
                Publish();
            }
        };
        events.goodbye = [this](const std::string& fingerprint, bool asleep) {
            const bool hadJob = m_genJobs.erase(fingerprint) > 0;
            if (m_table.OnGoodbye(fingerprint, asleep, Now()) || hadJob)
            {
                Publish();
            }
        };
        events.workers = [this](const std::string& fingerprint, const std::vector<PeerWorker>& workers) {
            if (!m_book.IsPaired(fingerprint))
            {
                return;
            }
            std::vector<PeerWorker>& known = m_peerWorkers[fingerprint];
            if (known != workers)
            {
                known = workers;
                Publish();
            }
        };
        events.subscribed = [this](const std::string&) { RefreshLocalWorkers(); };
        events.genJob = [this](const std::string& fingerprint, const PeerGenJob& job) {
            if (!m_book.IsPaired(fingerprint))
            {
                return;
            }
            const auto found = m_genJobs.find(fingerprint);
            if (!job.running)
            {
                if (found != m_genJobs.end())
                {
                    m_genJobs.erase(found);
                    Publish();
                }
                return;
            }
            m_genJobs[fingerprint] = HeardGenJob{job, Now()};
            Publish();
        };
        return events;
    }

    // ---- What other computers ask of this one ----

    void ShareService::HandleConnection(Channel& channel, const std::string& address)
    {
        TrackedScope tracked(m_channels, channel);
        Fields first;
        if (!channel.ReadFrame(first) || first.empty())
        {
            return;
        }
        const std::string peer = channel.PeerFingerprint();
        if (peer == m_identity.Fingerprint())
        {
            return;
        }
        ConnectionSession session{channel, peer, address};
        m_protocol.connection.Dispatch(session, std::move(first), m_book);
    }

    // Files arrived over a connection (a worker thread): tell the watchers and the app.
    void ShareService::OnBulkReceived(const BulkReceipt& receipt)
    {
        const std::string name = m_book.NameOf(receipt.peer);
        const std::string folder = m_settings.shareFolder + "/" + ReceivedFolder + "/" + receipt.sender;
        const int count = receipt.count;
        m_pool.Post([this, name, count, folder] {
            m_folder.Bump();
            if (m_callbacks.received)
            {
                m_callbacks.received(name, count, folder);
            }
        });
    }

    // A paired computer started a command here (a worker thread).
    void ShareService::OnRemoteRun(const std::string& peer, const std::string& name)
    {
        const std::string sender = m_book.NameOf(peer);
        m_pool.Post([this, sender, name] {
            if (m_callbacks.remoteRun)
            {
                m_callbacks.remoteRun(sender, name);
            }
        });
    }

    // A paired computer's new version of Gibson is in place (a worker thread).
    void ShareService::OnUpdateArrived(const std::string& peer, const std::string& archive)
    {
        const std::string sender = m_book.NameOf(peer);
        const bool needsApproval = m_settings.updatePolicy != UpdatePolicy::Auto;
        m_pool.Post([this, sender, archive, needsApproval] {
            if (m_callbacks.updateReceived)
            {
                m_callbacks.updateReceived(sender, archive, needsApproval);
            }
        });
    }

    // A paired computer started a generation job here (a worker thread).
    void ShareService::OnGenStarted(const std::string& peer, const std::string& label)
    {
        const std::string sender = m_book.NameOf(peer);
        std::cout << "gen: " << label << " for " << sender << std::endl;
        // A detached job Gibson finds still running when it starts began before it.
        const double startedAt = std::min(Now(), m_gen.job->Snapshot().startedAt);
        m_pool.Post([this, sender, label, startedAt] {
            m_localGen = {};
            m_localGen.running = true;
            m_localGen.label = label;
            m_localGenStarted = startedAt > 0 ? startedAt : Now();
            LocalGenChanged(true);
            if (m_callbacks.generating)
            {
                m_callbacks.generating(sender, label);
            }
        });
    }

    // Its worker printed a PROGRESS line (a worker thread).
    void ShareService::OnGenProgress(const std::string& peer, const std::string& label, const GenProgress& progress)
    {
        const std::string sender = m_book.NameOf(peer);
        m_pool.Post([this, sender, label, progress] {
            m_localGen.running = true;
            m_localGen.label = label;
            m_localGen.progress = progress.fraction;
            m_localGen.message = progress.message;
            LocalGenChanged(false);
            if (m_callbacks.genProgress)
            {
                m_callbacks.genProgress(sender, label, progress.fraction, progress.message);
            }
        });
    }

    void ShareService::OnGenEnded(const std::string& peer, const std::string& label, const std::string& outcome)
    {
        const std::string sender = m_book.NameOf(peer);
        std::cout << "gen: " << label << " for " << sender << ": " << outcome << std::endl;
        m_pool.Post([this, sender, label, outcome] {
            m_localGen = {};
            LocalGenChanged(true);
            if (m_callbacks.genEnded)
            {
                m_callbacks.genEnded(sender, label, outcome);
            }
        });
    }

    // The worker that has the job here said its name (a worker thread).
    void ShareService::OnGenWorker(const std::string&, const std::string& label, const std::string& worker)
    {
        m_pool.Post([this, label, worker] {
            if (m_localGen.running && m_localGen.label == label)
            {
                m_localGen.worker = worker;
                LocalGenChanged(true);
            }
        });
    }

    // How many detached jobs wait here changed (any thread).
    void ShareService::OnGenQueue(int queued)
    {
        m_pool.Post([this, queued] {
            if (m_localQueued != queued)
            {
                m_localQueued = queued;
                LocalGenChanged(true);
            }
        });
    }

    void ShareService::LocalGenChanged(bool now)
    {
        PeerGenJob shared = m_localGen;
        shared.lines.clear();
        shared.queued = m_localQueued;
        shared.elapsed = shared.running ? std::max(0.0, Now() - m_localGenStarted) : 0;
        m_stats.SetGenJob(shared);
        if (now || Now() - m_localGenDrawn >= GenRedrawSeconds)
        {
            m_localGenDrawn = Now();
            Publish();
        }
    }

    bool ShareService::StopLocalJob()
    {
        return m_gen.job->RequestStop();
    }

    void ShareService::RefreshLocalWorkers()
    {
        if (!m_running || !m_settings.generate || m_settings.genCommand.empty() || m_localWorkersAsking ||
            (m_localWorkersAt > 0 && Now() - m_localWorkersAt < WorkersFreshSeconds))
        {
            return;
        }
        m_localWorkersAsking = true;
        m_pool.Spawn([this, command = m_settings.genCommand] {
            std::string why;
            const std::optional<std::string> listed = RunGenVerb(command, "workers", GenCapsTimeoutSeconds, MaxWorkerListBytes, why,
                [this] { return m_pool.Stopping(); });
            std::vector<PeerWorker> workers = listed ? ParseGenWorkerList(*listed) : std::vector<PeerWorker>{};
            if (workers.empty())
            {
                // Not a dispatcher (or it failed): the command is the one worker.
                workers.push_back(LoneWorker(command));
            }
            m_pool.Post([this, workers = std::move(workers)] {
                m_localWorkersAsking = false;
                m_localWorkersAt = Now();
                m_stats.SetWorkers(workers);
                if (m_localWorkers != workers)
                {
                    m_localWorkers = workers;
                    Publish();
                }
            });
        });
    }

    std::optional<std::vector<ApiPeer>> ShareService::ApiPeers()
    {
        auto answer = std::make_shared<std::promise<std::vector<ApiPeer>>>();
        std::future<std::vector<ApiPeer>> peers = answer->get_future();
        m_pool.Post([this, answer] { answer->set_value(ApiPeersOf(Peers())); });
        if (peers.wait_for(std::chrono::milliseconds(ApiPeersWaitMs)) != std::future_status::ready)
        {
            return std::nullopt;
        }
        try
        {
            return peers.get();
        }
        catch (const std::future_error&)
        {
            // The pool closed before the main loop got to it.
            return std::nullopt;
        }
    }

    void ShareService::SetSharedCommands(std::vector<PeerCommand> commands)
    {
        if (m_sharedCommands.Set(std::move(commands)) && m_running)
        {
            // Watchers learn there is something new to ask for.
            m_folder.Bump();
        }
    }

    void ShareService::SayGoodbye(bool asleep)
    {
        if (!m_running || m_discovery.GoodbyeSent())
        {
            return;
        }
        m_links.SendAll({"GOODBYE", asleep ? "asleep" : "off"});
        m_discovery.SayGoodbye(asleep);
        // Give the writers a moment to put it on the wire.
        const auto links = m_links.All();
        for (unsigned waited = 0; waited < GoodbyeFlushMs; waited += GoodbyePollMs)
        {
            if (std::all_of(links.begin(), links.end(), [](const auto& link) { return link->Drained(); }))
            {
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(GoodbyePollMs));
        }
    }

    // ---- Stats ----

    void ShareService::SetWatching(bool watching)
    {
        // Remembered even before Start, so the first links ask for stats at once.
        m_stats.SetWatching(watching);
    }

    void ShareService::SetLocalStats(const PeerStats& stats)
    {
        if (m_running)
        {
            m_stats.SetLocalStats(stats);
        }
    }

    // ---- Who is paired ----

    void ShareService::SaveBook()
    {
        m_book.SaveWith(m_table.Known());
    }

    void ShareService::Forget(const std::string& fingerprint)
    {
        m_sends.Cancel(fingerprint);
        m_book.Forget(fingerprint);
        // Closing its connection makes it a stranger at once.
        m_links.Drop(fingerprint);
        m_table.Forget(fingerprint);
        m_stats.CheckWatched();
        m_peerCommands.erase(fingerprint);
        m_peerWorkers.erase(fingerprint);
        Publish();
    }

    void ShareService::Block(const std::string& fingerprint)
    {
        m_book.Block(fingerprint);
        Forget(fingerprint);
    }
}
