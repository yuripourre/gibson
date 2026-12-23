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
        // llm-backend's port when llm-serve relays to a server on this computer (a service a job may declare); else 0.
        int LocalLlmPort(const ShareSettings& settings)
        {
            const std::optional<LlmBackendAddress> backend = settings.llmServe ? ParseLlmBackend(settings.llmBackend) : std::nullopt;
            const bool local = backend && (backend->host == "127.0.0.1" || backend->host == "localhost" || backend->host == "::1" || backend->host == "[::1]");
            return local ? backend->port : 0;
        }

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
        , m_gen{m_settings.generate, m_settings.genCommand, m_settings.genTimeoutSeconds, m_settings.genFolder, m_settings.genLimits,
              [this](const GenJobRef& job, double startedAt) { OnGenStarted(job, startedAt); },
              [this](const GenJobRef& job, const std::string& outcome) { OnGenEnded(job, outcome); },
              [this](const GenJobRef& job, const GenProgress& progress) { OnGenProgress(job, progress); },
              [this](const GenJobRef& job, const std::string& worker) { OnGenWorker(job, worker); },
              [this](std::vector<GenQueuedJob> line) { OnGenQueue(std::move(line)); }, std::make_shared<GenBoard>(), &m_exec.enabled,
              m_settings.genCapabilities, m_settings.genServiceTimes, [this] { m_pool.Post([this] { LocalGenChanged(true); }); },
              LocalLlmPort(m_settings), MakeJobScope(m_settings.commandScopes, m_settings.genMemoryMax), m_settings.genEndedKept}
        , m_jobs{m_gen, m_settings.genJobsFolder}
        , m_client{m_identity, m_channels, [this](const std::string& fingerprint) { return m_book.UserOf(fingerprint); }}
        , m_book{m_settings.peersFile}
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
        , m_llm{m_settings.llmServe, ParseLlmBackend(m_settings.llmBackend), m_settings.llmStreams}
        , m_bulkServer{m_protocol.bulk, BulkServices{m_fs, m_book, m_folder, m_exec, m_sharedCommands, m_updates, m_gen, m_jobs, m_prism, m_llm, &m_show}, m_pool,
              [this](const BulkReceipt& receipt) { OnBulkReceived(receipt); }}
    {
        MakeBuiltinProtocol(m_protocol, ProtocolParts{m_selfName, m_selfUser, m_linkManager, m_bulkServer});
        AddPlugin(MakeExecPlugin());
        AddPlugin(MakeUpdatePlugin());
        AddPlugin(MakeGenPlugin());
        AddPlugin(MakePrismPlugin());
        AddPlugin(MakeLlmPlugin());
        m_show.SetStarted([this](const std::string& peer, const std::string& summary) {
            const std::string sender = m_book.NameOf(peer);
            m_pool.Post([this, sender, summary] {
                if (m_callbacks.showing)
                {
                    m_callbacks.showing(sender, summary);
                }
            });
        });
        // From a connection's thread to the app's.
        m_prism.SetSetter([this](const std::string& peer, const std::string& key, std::vector<uint8_t> mesh) {
            const std::string sender = m_book.NameOf(peer);
            m_pool.Post([this, sender, key, mesh = std::move(mesh)] {
                if (m_callbacks.prismSet)
                {
                    m_callbacks.prismSet(sender, key, mesh);
                }
            });
        });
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
        m_hosts.Stop();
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
        if (m_llmTimer != 0)
        {
            g_source_remove(m_llmTimer);
        }
        SaveBook();
        m_listener.Stop();
        m_channels.CloseAll();
        m_pool.Wait(WorkerWaitSeconds);
    }

    bool ShareService::Start()
    {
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
        m_selfUser = ValidSshAccount(g_get_user_name()) ? g_get_user_name() : "";
        m_identity.Describe(m_selfName, m_selfUser);
        m_table.SetSelf(m_identity.Fingerprint());
        m_table.SetLimits(m_settings.testMode ? MaxUnpairedPeers : MaxUnpairedPerAddress, MaxUnpairedPeers);
        const double now = Now();
        for (const KnownPeer& peer : m_book.Paired())
        {
            m_table.Remember(peer, now);
        }

        if (m_settings.shareSocket.empty() || !m_listener.Start(m_identity, [this](Channel& channel, const std::string& address) {
                WorkerScope scope(m_pool);
                HandleConnection(channel, address);
            }, m_settings.shareSocket))
        {
            std::cerr << "sharing is off: cannot open " << m_settings.shareSocket << std::endl;
            return false;
        }
        m_running = true;
        m_discovery.Start({m_identity.Fingerprint(), m_selfName, m_settings.sshPort, m_settings.testMode, m_settings.beaconPort, m_selfUser});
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
        if (m_llm.Enabled())
        {
            RefreshLocalLlmModels();
            m_llmTimer = g_timeout_add_seconds(static_cast<guint>(std::max(1, m_settings.llmPollSeconds)), [](gpointer data) -> gboolean {
                static_cast<ShareService*>(data)->RefreshLocalLlmModels();
                return G_SOURCE_CONTINUE;
            }, this);
        }
        // Detached jobs that ran on while Gibson was away, and the line of those still waiting.
        m_jobs.Start();
        // How many jobs could run here, for watchers' figures, before any job does.
        if (m_settings.generate && !m_settings.genCommand.empty())
        {
            LocalGenChanged(false);
        }
        std::cout << "sharing " << m_settings.shareFolder << " as \"" << m_selfName << "\" over ssh (port " << m_settings.sshPort << ")" << std::endl;
        Publish();
        // Last: its first round starts a thread that connects, which must not be
        // the first to load GIO's modules while this thread loads others (above).
        if (m_settings.hosts)
        {
            // An answer is what a beacon would have said: the door, and the port to dial.
            m_hosts.Start(m_settings.hosts, [this](const HostHeard& heard) {
                Beacon beacon;
                beacon.fingerprint = heard.fingerprint;
                beacon.port = heard.port;
                beacon.name = heard.name;
                beacon.user = heard.user;
                HandleBeacon(beacon, heard.address);
            });
        }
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
        if (m_llm.Enabled())
        {
            self.llmModels = m_llm.Models();
        }
        std::vector<PeerGenJob> local = LocalGenJobs(true);
        if (!local.empty())
        {
            self.gen = local.front();
            self.otherGen.assign(local.begin() + 1, local.end());
        }
        else
        {
            self.gen.queued = m_localQueued;
            self.gen.limit = m_settings.genLimits.jobs;
            self.gen.gpuSlots = GenGpuSlots();
            self.gen.line = m_localQueue;
        }
        views.push_back(std::move(self));
        for (PeerView& view : m_table.Views())
        {
            const auto progress = m_progress.find(view.fingerprint);
            if (progress != m_progress.end())
            {
                view.progress = progress->second.fraction;
                if (progress->second.fraction >= 0)
                {
                    view.transfer.running = true;
                    view.transfer.label = progress->second.current.empty() ? std::string("Sending files") : "Sending " + progress->second.current;
                    view.transfer.progress = progress->second.fraction;
                    view.transfer.worker = TransferWorkerName;
                }
                view.progressNote = progress->second.current;
                view.filesDone = progress->second.filesDone;
                view.filesTotal = progress->second.filesTotal;
                view.queued = progress->second.queued;
                view.waiting = progress->second.waiting;
            }
            view.updateSending = m_localGen.count(std::string(UpdateSendKeyPrefix) + view.fingerprint) > 0;
            const auto gen = m_genJobs.find(view.fingerprint);
            if (gen != m_genJobs.end())
            {
                const double since = std::max(0.0, Now() - gen->second.at);
                view.gen = gen->second.job;
                view.gen.elapsed += view.gen.running ? since : 0;
                view.otherGen = gen->second.others;
                for (PeerGenJob& other : view.otherGen)
                {
                    other.elapsed += since;
                }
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
            const auto llm = m_peerLlmModels.find(view.fingerprint);
            if (llm != m_peerLlmModels.end() && view.paired)
            {
                view.llmModels = llm->second;
            }
            const auto names = m_peerPortNames.find(view.fingerprint);
            if (names != m_peerPortNames.end() && view.paired)
            {
                view.portNames = names->second;
            }
            const auto web = m_peerWebPort.find(view.fingerprint);
            if (web != m_peerWebPort.end() && view.paired)
            {
                view.webPort = web->second;
            }
            const auto show = m_peerShow.find(view.fingerprint);
            if (show != m_peerShow.end() && view.paired)
            {
                view.show = show->second;
            }
            const auto heat = m_peerCpuTemp.find(view.fingerprint);
            if (heat != m_peerCpuTemp.end() && view.paired)
            {
                view.celsius = heat->second;
            }
            const auto links = m_peerLinks.find(view.fingerprint);
            if (links != m_peerLinks.end() && view.paired)
            {
                view.links = links->second;
            }
            view.host = m_hosts.EntryOf(view.fingerprint);
            const auto prism = m_peerPrismModel.find(view.fingerprint);
            if (prism != m_peerPrismModel.end() && view.paired)
            {
                view.prismModel = prism->second;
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
        // A place set while unpaired (or kept on the table) lands in peers.ini.
        SaveBook();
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
        // Answered only when it took a place: made-up fingerprints past the limits
        // get nothing back, and cost nothing to remember.
        if (beacon.query && !known && !beacon.goodbye && m_table.Knows(beacon.fingerprint))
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
        std::vector<std::string> frozen;
        if (m_table.Tick(Now(), &frozen))
        {
            Publish();
        }
        // The connection is up (sshd answers) but the program behind it is stuck: cut it. The link
        // ending marks the computer unlinked, and the dials below make a fresh one.
        for (const std::string& fingerprint : frozen)
        {
            std::cerr << "no sign of life from " << m_table.NameOf(fingerprint) << " over its link: dropping it to dial again" << std::endl;
            m_links.Drop(fingerprint);
            // Dropped links are no longer current, so no link-down event follows: say it here.
            m_table.OnLinkDown(fingerprint, Now());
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
        events.linkUp = [this](const std::string& fingerprint, const std::string& address, const std::string& said, const std::string& saidUser) {
            // A computer that got in through ssh and opened a link is one that was paired from its side:
            // that it can log in here is the trust, so this side keeps it too (unless it was blocked here).
            // It is a door here under the name its beacon had, or else the one it gave.
            if (!m_table.Paired(fingerprint) && !m_book.IsBlocked(fingerprint))
            {
                const std::string heard = m_table.NameOf(fingerprint);
                const std::string given = !heard.empty() ? heard : said;
                const std::string name = given.empty() ? "Computer " + ShortPeerId(fingerprint) : given;
                const std::string user = !m_table.UserOf(fingerprint).empty() ? m_table.UserOf(fingerprint) : saidUser;
                std::string where;
                uint16_t port = 0;
                m_table.Where(fingerprint, where, port);
                m_book.Pair(fingerprint, name, address, Now(), user, port);
                m_table.Remember({fingerprint, name, address, Now(), user, port}, Now());
                m_table.MarkPaired(fingerprint, name, Now());
                SaveBook();
            }
            if (m_table.OnLinkUp(fingerprint, Now(), address))
            {
                Publish();
            }
            RefreshCommands(fingerprint);
            if (m_llm.Enabled())
            {
                m_links.SendTo(fingerprint, EncodeLlmModels(m_llm.Models()));
            }
        };
        events.linkDown = [this](const std::string& fingerprint) {
            const bool hadJob = m_genJobs.erase(fingerprint) > 0;
            const bool hadModels = m_peerLlmModels.erase(fingerprint) > 0;
            if (m_table.OnLinkDown(fingerprint, Now()) || hadJob || hadModels)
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
        events.llmModels = [this](const std::string& fingerprint, const std::vector<std::string>& models) {
            if (!m_book.IsPaired(fingerprint))
            {
                return;
            }
            std::vector<std::string> sorted = models;
            std::sort(sorted.begin(), sorted.end());
            const auto known = m_peerLlmModels.find(fingerprint);
            if (sorted.empty() ? known != m_peerLlmModels.end() : known == m_peerLlmModels.end() || known->second != sorted)
            {
                if (sorted.empty())
                {
                    m_peerLlmModels.erase(fingerprint);
                }
                else
                {
                    m_peerLlmModels[fingerprint] = std::move(sorted);
                }
                Publish();
            }
        };
        events.goodbye = [this](const std::string& fingerprint, bool asleep) {
            const bool hadJob = m_genJobs.erase(fingerprint) > 0;
            const bool hadModels = m_peerLlmModels.erase(fingerprint) > 0;
            if (m_table.OnGoodbye(fingerprint, asleep, Now()) || hadJob || hadModels)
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
        events.portNames = [this](const std::string& fingerprint, const std::vector<PeerPortName>& names) {
            if (!m_book.IsPaired(fingerprint))
            {
                return;
            }
            std::vector<PeerPortName>& known = m_peerPortNames[fingerprint];
            if (known != names)
            {
                known = names;
                Publish();
            }
        };
        events.webPort = [this](const std::string& fingerprint, uint16_t port) {
            if (!m_book.IsPaired(fingerprint))
            {
                return;
            }
            uint16_t& known = m_peerWebPort[fingerprint];
            if (known != port)
            {
                known = port;
                Publish();
            }
        };
        events.show = [this](const std::string& fingerprint, bool on) {
            if (!m_book.IsPaired(fingerprint))
            {
                return;
            }
            bool& known = m_peerShow[fingerprint];
            if (known != on)
            {
                known = on;
                Publish();
            }
        };
        events.netLinks = [this](const std::string& fingerprint, const std::vector<PeerLink>& links) {
            if (!m_book.IsPaired(fingerprint))
            {
                return;
            }
            std::vector<PeerLink>& known = m_peerLinks[fingerprint];
            if (known != links)
            {
                known = links;
                Publish();
            }
        };
        events.cpuTemp = [this](const std::string& fingerprint, int celsius) {
            if (!m_book.IsPaired(fingerprint))
            {
                return;
            }
            int& known = m_peerCpuTemp[fingerprint];
            if (known != celsius)
            {
                known = celsius;
                Publish();
            }
        };
        events.prismModel = [this](const std::string& fingerprint, const std::string& key) {
            if (!m_book.IsPaired(fingerprint))
            {
                return;
            }
            std::string& known = m_peerPrismModel[fingerprint];
            if (known != key)
            {
                known = key;
                Publish();
            }
        };
        events.subscribed = [this](const std::string&) { RefreshLocalWorkers(); };
        events.genJob = [this](const std::string& fingerprint, const PeerGenJob& job, const std::vector<PeerGenJob>& others) {
            if (!m_book.IsPaired(fingerprint))
            {
                return;
            }
            const auto found = m_genJobs.find(fingerprint);
            // Idle, it is kept for its limit and line (its free slots); an older Gibson's idle frame says neither.
            if (!job.running && job.limit <= 0 && job.queued <= 0)
            {
                if (found != m_genJobs.end())
                {
                    m_genJobs.erase(found);
                    Publish();
                }
                return;
            }
            const bool changed = found == m_genJobs.end() || found->second.job != job || found->second.others != others || job.running;
            m_genJobs[fingerprint] = HeardGenJob{job, others, Now()};
            if (changed)
            {
                Publish();
            }
        };
        return events;
    }

    // ---- What other computers ask of this one ----

    void ShareService::HandleConnection(Channel& channel, const std::string& address)
    {
        TrackedScope tracked(m_channels, channel);
        const std::string peer = channel.PeerFingerprint();
        // Whoever is here got in through ssh. A computer this one blocked is refused all the same,
        // and any computer has a few seconds for its first frame: connections that say nothing
        // cannot use up the ones that do.
        if (m_book.IsBlocked(peer) || peer == m_identity.Fingerprint())
        {
            return;
        }
        channel.SetReadDeadline(g_get_monotonic_time() + static_cast<int64_t>(FirstFrameSeconds) * G_USEC_PER_SEC);
        Fields first;
        const bool read = channel.ReadFrame(first);
        channel.SetReadDeadline(0);
        if (!read || first.empty())
        {
            return;
        }
        ConnectionSession session{channel, peer, address};
        m_protocol.connection.Dispatch(session, std::move(first));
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
    void ShareService::OnGenStarted(const GenJobRef& job, double startedAt)
    {
        const std::string sender = m_book.NameOf(job.peer);
        std::cout << "gen: " << job.label << " for " << sender << std::endl;
        m_pool.Post([this, job, sender, startedAt] {
            LocalGenJob& local = m_localGen[job.key];
            local = {};
            local.job.running = true;
            local.job.label = job.label;
            local.job.gpu = std::find(job.needs.begin(), job.needs.end(), "gpu") != job.needs.end();
            // A detached job Gibson finds still running when it starts began before it.
            local.startedAt = startedAt > 0 ? std::min(startedAt, Now()) : Now();
            LocalGenChanged(true);
            if (m_callbacks.generating)
            {
                m_callbacks.generating(job.key, sender, job.label);
            }
        });
    }

    // Its worker printed a PROGRESS line (a worker thread).
    void ShareService::OnGenProgress(const GenJobRef& job, const GenProgress& progress)
    {
        const std::string sender = m_book.NameOf(job.peer);
        m_pool.Post([this, job, sender, progress] {
            const auto found = m_localGen.find(job.key);
            if (found == m_localGen.end())
            {
                return;
            }
            found->second.job.progress = progress.fraction;
            found->second.job.message = progress.message;
            LocalGenChanged(false);
            if (m_callbacks.genProgress)
            {
                m_callbacks.genProgress(job.key, sender, job.label, progress.fraction, progress.message);
            }
        });
    }

    void ShareService::OnGenEnded(const GenJobRef& job, const std::string& outcome)
    {
        const std::string sender = m_book.NameOf(job.peer);
        std::cout << "gen: " << job.label << " for " << sender << ": " << outcome << std::endl;
        m_pool.Post([this, job, sender, outcome] {
            m_localGen.erase(job.key);
            LocalGenChanged(true);
            if (m_callbacks.genEnded)
            {
                m_callbacks.genEnded(job.key, sender, job.label, outcome);
            }
        });
    }

    // The worker that has a job here said its name (a worker thread).
    void ShareService::OnGenWorker(const GenJobRef& job, const std::string& worker)
    {
        m_pool.Post([this, job, worker] {
            const auto found = m_localGen.find(job.key);
            if (found != m_localGen.end())
            {
                found->second.job.worker = worker;
                LocalGenChanged(true);
            }
        });
    }

    // The detached jobs waiting here changed (any thread).
    void ShareService::OnGenQueue(std::vector<GenQueuedJob> line)
    {
        m_pool.Post([this, line = std::move(line)] {
            const int queued = static_cast<int>(std::min(line.size(), static_cast<size_t>(MaxGenJobsKept)));
            std::vector<PeerQueuedJob> jobs;
            const size_t count = std::min(line.size(), MaxQueuedJobsTold);
            jobs.reserve(count);
            for (size_t i = 0; i < count; ++i)
            {
                const GenQueuedJob& job = line[i];
                PeerQueuedJob brick;
                brick.label = job.label;
                brick.id = ValidGenJobId(job.id) ? job.id : std::string();
                brick.gpu = std::find(job.needs.begin(), job.needs.end(), "gpu") != job.needs.end();
                brick.core = job.worker == UpdateWorkerName;
                jobs.push_back(std::move(brick));
            }
            if (m_localQueued == queued && m_localQueue == jobs)
            {
                return;
            }
            m_localQueued = queued;
            m_localQueue = std::move(jobs);
            LocalGenChanged(true);
        });
    }

    std::vector<PeerGenJob> ShareService::LocalGenJobs(bool withLines) const
    {
        std::vector<std::pair<std::string, const LocalGenJob*>> order;
        for (const auto& [key, local] : m_localGen)
        {
            order.emplace_back(key, &local);
        }
        std::stable_sort(order.begin(), order.end(), [](const auto& a, const auto& b) { return a.second->startedAt < b.second->startedAt; });
        std::vector<PeerGenJob> jobs;
        for (const auto& [key, local] : order)
        {
            PeerGenJob job = local->job;
            job.elapsed = std::max(0.0, Now() - local->startedAt);
            job.key = key;
            job.id = ValidGenJobId(key) ? key : std::string();
            if (withLines)
            {
                const std::shared_ptr<GenJobState> state = m_gen.board->Find(key);
                const std::vector<std::string> lines = state ? state->Snapshot().lines : std::vector<std::string>{};
                const size_t keep = std::min(lines.size(), OwnJobLines);
                job.lines.assign(lines.end() - static_cast<std::ptrdiff_t>(keep), lines.end());
            }
            jobs.push_back(std::move(job));
        }
        // The computer's line and limit go with the first job, as on the wire.
        if (!jobs.empty())
        {
            jobs.front().queued = m_localQueued;
            jobs.front().limit = m_settings.genLimits.jobs;
            jobs.front().gpuSlots = GenGpuSlots();
            jobs.front().line = m_localQueue;
        }
        return jobs;
    }

    int ShareService::GenGpuSlots() const
    {
        return std::max(0, m_settings.genLimits.LimitOf("gpu").value_or(0) - m_jobs.ServiceHeld("gpu"));
    }

    void ShareService::LocalGenChanged(bool now)
    {
        std::vector<PeerGenJob> jobs = LocalGenJobs(false);
        PeerGenJob first;
        first.queued = m_localQueued;
        first.limit = m_settings.genLimits.jobs;
        first.gpuSlots = GenGpuSlots();
        first.line = m_localQueue;
        if (!jobs.empty())
        {
            first = jobs.front();
            jobs.erase(jobs.begin());
        }
        m_stats.SetGenJob(first, jobs);
        if (now || Now() - m_localGenDrawn >= GenRedrawSeconds)
        {
            m_localGenDrawn = Now();
            Publish();
        }
    }

    bool ShareService::StopLocalJobByKey(const std::string& key)
    {
        const std::shared_ptr<GenJobState> state = m_gen.board->Find(key);
        return state && state->RequestStop();
    }

    bool ShareService::StopLocalJob(const std::string& worker)
    {
        if (worker.empty())
        {
            return m_gen.board->RequestStop() > 0;
        }
        // A job that has not said which worker has it stands on the first figure.
        const std::string first = m_localWorkers.empty() ? std::string() : m_localWorkers.front().name;
        return m_gen.board->RequestStop([&](const GenJobSnapshot& job) { return job.worker == worker || (job.worker.empty() && worker == first); }) > 0;
    }

    void ShareService::RefreshLocalWorkers()
    {
        if (!m_running || !m_settings.generate || m_settings.genCommand.empty() || m_localWorkersAsking ||
            (m_localWorkersAt > 0 && Now() - m_localWorkersAt < WorkersFreshSeconds))
        {
            return;
        }
        m_localWorkersAsking = true;
        m_pool.Spawn([this, command = m_settings.genCommand, environment = GenCommandEnvironment(m_gen)] {
            std::string why;
            const std::optional<std::string> listed = RunGenVerb(command, "workers", GenCapsTimeoutSeconds, MaxWorkerListBytes, why,
                [this] { return m_pool.Stopping(); }, environment);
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

    std::optional<std::vector<PeerView>> ShareService::PeersFromAnyThread()
    {
        auto answer = std::make_shared<std::promise<std::vector<PeerView>>>();
        std::future<std::vector<PeerView>> peers = answer->get_future();
        m_pool.Post([this, answer] { answer->set_value(Peers()); });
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

    std::optional<std::vector<ApiPeer>> ShareService::ApiPeers()
    {
        const std::optional<std::vector<PeerView>> peers = PeersFromAnyThread();
        if (!peers)
        {
            return std::nullopt;
        }
        return ApiPeersOf(*peers);
    }

    std::unique_ptr<LlmCall> ShareService::OpenLlm(const PeerView& node, const std::string& method, const std::string& path, const std::string& body,
        std::string& error)
    {
        if (!m_running || m_pool.Stopping())
        {
            error = "Gibson is shutting down.";
            return nullptr;
        }
        if (node.self)
        {
            return CallBackend(m_llm, method, path, body, error);
        }
        if (!node.paired || node.address.empty() || node.port == 0)
        {
            error = "That computer is not reachable.";
            return nullptr;
        }
        TrackedChannel channel = m_client.Connect(node.address, node.port, node.fingerprint, error, node.user);
        if (!channel)
        {
            error = "Could not connect.";
            return nullptr;
        }
        return CallOverChannel(std::move(channel), method, path, body, error);
    }

    void ShareService::RefreshLocalLlmModels()
    {
        if (!m_running || !m_llm.Enabled() || m_llmPolling || !m_llm.Backend())
        {
            return;
        }
        m_llmPolling = true;
        const LlmBackendAddress backend = *m_llm.Backend();
        m_pool.Spawn([this, backend] {
            std::optional<std::vector<std::string>> models = FetchBackendModels(backend);
            m_pool.Post([this, models = std::move(models)]() mutable {
                m_llmPolling = false;
                ApplyLocalLlmModels(models.value_or(std::vector<std::string>{}));
            });
        });
    }

    void ShareService::ApplyLocalLlmModels(std::vector<std::string> models)
    {
        if (m_llm.SetModels(std::move(models)))
        {
            m_links.SendAll(EncodeLlmModels(m_llm.Models()));
            Publish();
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

    void ShareService::SetLocalPortNames(const std::vector<PeerPortName>& names)
    {
        if (m_running)
        {
            m_stats.SetPortNames(names);
        }
    }

    void ShareService::SetLocalUpdate(const std::string& label, const std::string& key)
    {
        if (label.empty())
        {
            if (m_localGen.erase(key) > 0)
            {
                LocalGenChanged(true);
            }
            return;
        }
        LocalGenJob& local = m_localGen[key];
        if (local.startedAt == 0)
        {
            local.startedAt = Now();
        }
        local.job.running = true;
        local.job.label = label;
        local.job.worker = UpdateWorkerName;
        local.job.progress = -1;
        LocalGenChanged(true);
    }

    void ShareService::SetLocalPrismModel(const std::string& key)
    {
        // Held from the start; watchers come only once running.
        m_prism.SetShown(key);
        m_stats.SetPrismModel(key);
    }

    void ShareService::SetLocalCpuTemp(int celsius)
    {
        if (m_running)
        {
            m_stats.SetCpuTemp(celsius);
        }
    }

    void ShareService::SetLocalNetLinks(std::vector<PeerLink> links)
    {
        if (m_running)
        {
            m_stats.SetNetLinks(std::move(links));
        }
    }

    void ShareService::SetLocalWebPort(uint16_t port)
    {
        if (m_running)
        {
            m_stats.SetWebPort(port);
        }
    }

    void ShareService::SetRemoteCommands(bool on)
    {
        m_exec.enabled = on;
        RefreshShow();
    }

    void ShareService::SetHasDisplay(bool has)
    {
        m_hasDisplay = has;
        RefreshShow();
    }

    void ShareService::RefreshShow()
    {
        if (m_running)
        {
            m_stats.SetShow(m_exec.enabled.load() && m_hasDisplay);
        }
    }

    // ---- Who is paired ----

    void ShareService::SaveBook()
    {
        m_book.SaveWith(m_table.Known());
    }

    void ShareService::SetIslandPlace(const std::string& fingerprint, float x, float z)
    {
        if (!m_table.SetIslandPlace(fingerprint, x, z))
        {
            return;
        }
        m_book.SetIslandPlace(fingerprint, x, z);
        Publish();
    }

    void ShareService::SetIslandLocked(const std::string& fingerprint, bool locked)
    {
        if (!m_table.SetIslandLocked(fingerprint, locked))
        {
            return;
        }
        m_book.SetIslandLocked(fingerprint, locked);
        Publish();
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
        m_peerPortNames.erase(fingerprint);
        m_peerLlmModels.erase(fingerprint);
        m_peerWebPort.erase(fingerprint);
        m_peerShow.erase(fingerprint);
        m_peerCpuTemp.erase(fingerprint);
        m_peerLinks.erase(fingerprint);
        m_peerPrismModel.erase(fingerprint);
        Publish();
    }

    void ShareService::Block(const std::string& fingerprint)
    {
        m_book.Block(fingerprint);
        Forget(fingerprint);
    }
}
