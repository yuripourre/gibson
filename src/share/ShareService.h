#pragma once

// Other Gibsons on the network, from this one's side: it announces itself,
// hears the others, pairs with them, keeps a connection to each paired one
// for live stats and goodbyes, and moves files. Created and used on the main
// thread; its network work runs on worker threads and reports back through
// the main loop.
//
// This class only wires the parts together; each job has a class of its own:
// Discovery (beacons), Pairing, LinkRegistry (control links), StatsExchange,
// SendQueues, FetchCache, SleepWatch, ShareFolderWatch, GuardedPeerBook.

#include "BuiltinProtocol.h"
#include "ShareApi.h"
#include "BulkClient.h"
#include "BulkServer.h"
#include "Channel.h"
#include "ChannelTracker.h"
#include "Discovery.h"
#include "FetchCache.h"
#include "GenJobs.h"
#include "Generation.h"
#include "GuardedPeerBook.h"
#include "HostProbe.h"
#include "Identity.h"
#include "LinkRegistry.h"
#include "LinkManager.h"
#include "LlmServe.h"
#include "Listener.h"
#include "LocalApi.h"
#include "Net.h"
#include "PeerTable.h"
#include "Plugin.h"
#include "PrismMeshes.h"
#include "RemoteExec.h"
#include "SendPlan.h"
#include "SendQueues.h"
#include "ShareFolderWatch.h"
#include "ShareFs.h"
#include "SharedCommands.h"
#include "ShareTypes.h"
#include "SleepWatch.h"
#include "StatsExchange.h"
#include "UpdateInbox.h"
#include "WorkerPool.h"

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace Gibson
{
    constexpr unsigned DialTickMs = 2000;

    struct ShareSettings
    {
        // Where identity and peers.ini live, and the folder that is shared.
        std::string dataFolder;
        std::string peersFile;
        std::string shareFolder;
        std::string cacheFolder;
        // Several instances on one machine, for tests: loopback counts as a network.
        bool testMode{};
        // The discovery port (DiscoverySettings::beaconPort).
        uint16_t beaconPort{BeaconPort};
        // Where this computer's ssh listens, which beacons tell the others (a computer
        // is reached through it; Gibson has no port of its own).
        uint16_t sshPort{SshPort};
        // The private socket `gibson-attach --stdio` connects to when someone logs in
        // to reach this Gibson (LocalApi.h: ShareSocketPath).
        std::string shareSocket;
        // Whether paired computers may run commands here.
        bool remoteCommands{};
        // Run those in a systemd user scope (tests have no user manager).
        bool commandScopes{true};
        // What happens when a paired computer sends a new version of Gibson, and
        // the private folder it is kept in until it is built.
        UpdatePolicy updatePolicy{UpdatePolicy::Ask};
        std::string updateFolder;
        // Whether paired computers may run generation jobs here, with which
        // worker, for how long, and where their job folders go.
        bool generate{};
        std::string genCommand;
        int genTimeoutSeconds{DefaultGenTimeoutSeconds};
        // The memory cap of each job, as gen-memory-max says it (JobScope.h: JobMemoryMax; empty: auto).
        // Jobs run in scopes of their own when commandScopes is on and the user manager makes them.
        std::string genMemoryMax;
        std::string genFolder;
        // What may run at once (gen-jobs, [gen-resources]; GenSlots.h).
        GenLimits genLimits;
        // What this computer offers, read again each time it is wanted ([gen-capabilities];
        // GenSettings::capabilities); empty: genLimits.capabilities.
        std::function<GenCapabilities()> genCapabilities;
        // How long a declared service may take to answer (the defaults; shorter in tests).
        GenServiceTimes genServiceTimes;
        // Ended jobs kept (gen-jobs-kept), asked each time; empty: DefaultGenEndedKept.
        std::function<int()> genEndedKept;
        // Where detached jobs are kept until fetched (~/.cache/gibson/jobs); empty: no detached jobs.
        std::string genJobsFolder;
        // Whether paired computers may use the language model server here (the
        // OpenAI-compatible server at llmBackend), how many requests at once, and how
        // often its model list is read.
        bool llmServe{};
        std::string llmBackend{"http://127.0.0.1:11434"};
        int llmStreams{4};
        int llmPollSeconds{30};
        // The socket programs of this user ask for the paired computers on
        // (see LocalApi.h); empty: none.
        std::string apiSocket;
        // Computers added by address (gibson.conf hosts=), asked again for each probe; empty: none.
        HostProbe::Hosts hosts;
    };

    struct ShareCallbacks
    {
        // The doors changed.
        std::function<void(std::vector<PeerView>)> peersChanged;
        // Someone sent files into our share.
        std::function<void(const std::string& sender, int count, const std::string& folder)> received;
        // Whether any paired machine is watching our stats.
        std::function<void(bool)> watchedChanged;
        // A peer's shared folder changed.
        std::function<void(const std::string& fingerprint)> shareChanged;
        // A paired computer started a command here: who, and its name.
        std::function<void(const std::string& sender, const std::string& name)> remoteRun;
        // A paired computer is showing a picture or a video here: who, and what ("photo.jpg", "3 files").
        std::function<void(const std::string& sender, const std::string& summary)> showing;
        // A paired computer sent a new version of Gibson, kept in `archive`: who,
        // and whether the user must say yes before it is built (the policy is "ask").
        std::function<void(const std::string& sender, const std::string& archive, bool needsApproval)> updateReceived;
        // A paired computer started a generation job here: which (a key of its
        // own while it runs; several may run at once), who, and its label.
        std::function<void(const std::string& job, const std::string& sender, const std::string& label)> generating;
        // Its worker reported progress (0..1, and what it is doing).
        std::function<void(const std::string& job, const std::string& sender, const std::string& label, float progress, const std::string& message)>
            genProgress;
        // It ended: how ("exit 0", "Cancelled.", "connection lost"...).
        std::function<void(const std::string& job, const std::string& sender, const std::string& label, const std::string& outcome)> genEnded;
        // A paired computer (allowed by remote commands) set the model on our
        // CPU prism: who, the key, and the mesh, its SHA-256 already checked;
        // both empty to go back to a plain prism.
        std::function<void(const std::string& sender, const std::string& key, const std::vector<uint8_t>& mesh)> prismSet;
    };

    class ShareService : public ShareApi
    {
    public:
        ShareService(ShareSettings settings, ShareCallbacks callbacks);
        ~ShareService();
        ShareService(const ShareService&) = delete;
        ShareService& operator=(const ShareService&) = delete;

        // Starts everything; false (with a line on stderr) when sharing cannot run.
        bool Start();
        bool Running() const { return m_running; }
        // Says goodbye (asleep, or for good) to every machine. Idempotent.
        void SayGoodbye(bool asleep);

        const std::string& Fingerprint() const override { return m_identity.Fingerprint(); }
        const std::string& SelfName() const { return m_selfName; }
        const std::string& ShareFolder() const override { return m_settings.shareFolder; }
        const std::string& CacheFolder() const { return m_settings.cacheFolder; }
        // The doors: this machine first, then the others.
        std::vector<PeerView> Peers() const override;
        bool IsPaired(const std::string& fingerprint) const override;

        // Asks the computers added by address who they are now (one was just added).
        void ProbeHostsNow() override { m_hosts.ProbeNow(); }

        // Our world is on screen, so ask paired machines for their stats.
        void SetWatching(bool watching) override;
        void SetLocalStats(const PeerStats& stats) override;
        // Who listens on our ports, for watchers to show (PORTNAMES).
        void SetLocalPortNames(const std::vector<PeerPortName>& names) override;
        // Where we serve browser terminals (0: nowhere), for watchers to open (WEBPORT).
        void SetLocalWebPort(uint16_t port) override;
        // How hot our CPU is (°C, 0: unknown), for watchers to show (CPUTEMP).
        void SetLocalCpuTemp(int celsius) override;
        // This computer's network interfaces, for the paired computers' islands.
        void SetLocalNetLinks(std::vector<PeerLink> links) override;
        // The key of the model on our CPU prism (empty: a plain one), for
        // watchers to show (PRISMMODEL) and fetch (PRISMMESH). Held until Start.
        void SetLocalPrismModel(const std::string& key) override;
        // Where PRISMMESH reads the shown mesh from (any thread).
        void SetPrismMeshReader(PrismMeshes::Reader reader) override { m_prism.SetReader(std::move(reader)); }
        // The mesh of the model on a paired computer's prism, by its key (PRISMMODEL): the
        // bytes on success (their SHA-256 checked against `key`), or why not. On the main thread.
        void FetchPrismMesh(const std::string& fingerprint, const std::string& key,
            std::function<void(bool ok, std::vector<uint8_t> mesh, const std::string& error)> done) override;
        // Sets the model on a paired computer's prism (it must allow remote commands): `mesh`
        // is what `key` names; both empty to go back to a plain prism. On the main thread.
        void SetPeerPrism(const std::string& fingerprint, const std::string& key, std::vector<uint8_t> mesh,
            std::function<void(bool ok, const std::string& error)> done) override;
        // An update is being installed here (the label says from whom), shown as a worker at work; empty: it ended.
        // `key` tells the install from an update being sent ("update-send-<fingerprint>").
        void SetLocalUpdate(const std::string& label, const std::string& key = "update-install") override;
        // Whether paired computers may run commands here, from now on.
        void SetRemoteCommands(bool on) override;
        bool RemoteCommands() const override { return m_exec.enabled; }
        // This process can open a window (a desktop session). With remote commands on,
        // paired computers are told, and the screen appears on their islands.
        void SetHasDisplay(bool has);
        bool BeingWatched() const override { return m_stats.BeingWatched(); }

        // Pairing: logs in to the computer with ssh, and keeps it when that works;
        // `progress` runs once, with the result.
        void Pair(const std::string& fingerprint, std::function<void(const PairProgress&)> progress) override;
        void Forget(const std::string& fingerprint) override;
        void Block(const std::string& fingerprint) override;
        // Where its island stands in the landscape; remembered when paired.
        void SetIslandPlace(const std::string& fingerprint, float x, float z) override;
        // Pins its island in place, or frees it; remembered when paired.
        void SetIslandLocked(const std::string& fingerprint, bool locked) override;

        void List(const std::string& fingerprint, const std::string& relative, std::function<void(RemoteListing)> done) override;
        // Downloads into the cache; `done` gets the local path or an error.
        void Fetch(const std::string& fingerprint, const std::string& relative, std::function<void(bool ok, const std::string& pathOrError)> done) override;
        // Sends files and folders; `progress` runs on the main thread until finished.
        void Send(const std::string& fingerprint, std::vector<std::string> paths, std::function<void(const SendProgress&)> progress) override;
        // The commands paired computers may see and run here; they hear when it changes.
        void SetSharedCommands(std::vector<PeerCommand> commands) override;

        // Sends a source archive of Gibson to a paired computer, which keeps it
        // until its user lets it build. `done` runs on the main thread.
        void SendUpdate(const std::string& fingerprint, const std::string& archive, std::function<void(bool ok, const std::string& error)> done) override;

        // Stops the generation jobs running here for paired computers: every
        // one, or those `worker` has (a job whose worker has not said goes with
        // the first worker, as its figure shows it). False when none runs.
        bool StopLocalJob(const std::string& worker = {}) override;
        // Stops one of them, by its key (PeerGenJob::key); false when it does not run.
        bool StopLocalJobByKey(const std::string& key) override;
        // Takes a detached job off the line, or stops it if it is running. `fingerprint`
        // is this computer or a paired one. `done` runs on the main thread.
        void CancelJob(const std::string& fingerprint, const std::string& id, std::function<void(bool ok, const std::string& error)> done) override;

        // Starts a command on a paired computer. `done` runs on the main thread
        // with the open stream, or null and why not.
        void OpenExec(const std::string& fingerprint, ExecRequest request,
            std::function<void(std::shared_ptr<ExecStream> stream, const std::string& error)> done) override;

        // Sends local files to a paired computer and has it open them fullscreen.
        // `done` runs on the main thread.
        void Show(const std::string& fingerprint, std::vector<std::string> paths, std::function<void(bool ok, const std::string& error)> done) override;
        // Stops the showing this computer started there. `done` runs on the main thread.
        void StopShow(const std::string& fingerprint, std::function<void(bool ok, const std::string& error)> done) override;
        // pause, next, previous, forward, back, or subtitles, for the showing this computer started there.
        void ControlShow(const std::string& fingerprint, const std::string& command, std::function<void(bool ok, const std::string& error)> done) override;

        // The verbs this computer understands. Add handlers before Start().
        ShareProtocol& Protocol() { return m_protocol; }
        // Adds a feature (verbs, control frames, services); before Start().
        void AddPlugin(std::unique_ptr<Plugin> plugin);
        // The services the plugins ask to be recognised by port.
        const std::vector<ServiceSpec>& PluginServices() const { return m_pluginServices; }

        // Test hooks.
        void ForgetAddressesForTests() { m_discovery.ForgetRepliesForTests(); }

    private:
        // Main thread.
        void Publish();
        void HandleBeacon(const Beacon& beacon, uint32_t address);
        void OnSleep(bool starting);
        void DialTick();
        void Dial(const std::string& fingerprint);
        void OnBulkReceived(const BulkReceipt& receipt);
        void OnRemoteRun(const std::string& peer, const std::string& name);
        void OnUpdateArrived(const std::string& peer, const std::string& archive);
        void OnGenStarted(const GenJobRef& job, double startedAt);
        void OnGenEnded(const GenJobRef& job, const std::string& outcome);
        void OnGenProgress(const GenJobRef& job, const GenProgress& progress);
        void OnGenWorker(const GenJobRef& job, const std::string& worker);
        void OnGenQueue(std::vector<GenQueuedJob> line);
        // This computer's job changed: tell watchers, and redraw our own figures
        // (at once for a start, an end or a new worker; otherwise at most every GenRedrawSeconds).
        void LocalGenChanged(bool now);
        // The GPU slots jobs may take here: [gen-resources] gpu less those services hold (the figures' violet ones).
        int GenGpuSlots() const;
        // Asks `<gen-command> workers` again unless the answer is fresh (or one is on its way).
        void RefreshLocalWorkers();
        // The paired computers, for the local socket (its thread): asked of the main loop.
        std::optional<std::vector<ApiPeer>> ApiPeers();

    public:
        // The doors as Peers() lists them, asked of the main loop from another thread (waits up to
        // two seconds; nullopt when it cannot answer, e.g. while shutting down).
        std::optional<std::vector<PeerView>> PeersFromAnyThread();
        // A request for the language model server on `node` (this computer: its own server, directly;
        // a paired one: over ssh). Callable from any thread; blocks while connecting. Null and `error` on failure.
        std::unique_ptr<LlmCall> OpenLlm(const PeerView& node, const std::string& method, const std::string& path, const std::string& body,
            std::string& error);

    private:
        // Reads the local server's model list now, and tells the others when it changed.
        void RefreshLocalLlmModels();
        void ApplyLocalLlmModels(std::vector<std::string> models);
        // Asks a paired computer which commands it shares.
        void RefreshCommands(const std::string& fingerprint);
        PeerEvents MakePeerEvents();
        void OnSendStatus(const std::string& fingerprint, const SendStatus& status, bool idle);
        void OnPaired(const std::string& fingerprint, const std::string& name);
        void SaveBook();
        // Tells watchers whether this computer will show a picture, from remote commands and the display.
        void RefreshShow();

        // Worker threads.
        void HandleConnection(Channel& channel, const std::string& address);

        ShareSettings m_settings;
        ShareCallbacks m_callbacks;
        ExecSettings m_exec;
        SharedCommandBook m_sharedCommands;
        UpdateInbox m_updates;
        GenSettings m_gen;
        // Uses m_gen; stopped first thing in the destructor, as its thread posts to m_pool.
        GenJobs m_jobs;
        // The prism's mesh, served and set over connections.
        PrismMeshes m_prism;
        Identity m_identity;
        ShareFs m_fs;
        std::string m_selfName;
        // The account Gibson runs as, which others log in as.
        std::string m_selfUser;
        bool m_running{};

        // The parts. Order matters: each may use the ones above it.
        WorkerPool m_pool;
        ChannelTracker m_channels;
        BulkClient m_client;
        GuardedPeerBook m_book;
        LinkRegistry m_links;
        StatsExchange m_stats;
        FetchCache m_cache;
        SendQueues m_sends;
        ShareFolderWatch m_folder;
        SleepWatch m_sleep;
        Discovery m_discovery;
        HostProbe m_hosts{m_pool, m_channels, m_identity};
        Listener m_listener;

        // How requests are understood and answered.
        ShareProtocol m_protocol;
        std::vector<std::unique_ptr<Plugin>> m_plugins;
        std::vector<ServiceSpec> m_pluginServices;
        ControlServices m_controlServices;
        LinkManager m_linkManager;
        // Opens what a paired computer drops on the screen. Before the server, which points at it.
        ShowStage m_show;
        bool m_hasDisplay{};
        LlmServe m_llm;
        BulkServer m_bulkServer;
        LocalApi m_api;

        // Main thread only.
        PeerTable m_table;
        guint m_dialTimer{};
        guint m_llmTimer{};
        bool m_llmPolling{};
        // The language models each paired computer last told it serves (LLMMODELS).
        std::map<std::string, std::vector<std::string>> m_peerLlmModels;
        std::map<std::string, SendStatus> m_progress;
        // The jobs paired computers run (their GENJOB frames), and when each was heard.
        struct HeardGenJob
        {
            PeerGenJob job;
            std::vector<PeerGenJob> others;
            double at{};
        };
        std::map<std::string, HeardGenJob> m_genJobs;
        // What each paired computer last said it shares.
        std::map<std::string, std::vector<PeerCommand>> m_peerCommands;
        // The generation workers each paired computer last told about (WORKERS).
        std::map<std::string, std::vector<PeerWorker>> m_peerWorkers;
        // Who listens on each paired computer's ports, as it last told (PORTNAMES).
        std::map<std::string, std::vector<PeerPortName>> m_peerPortNames;
        // Where each paired computer serves its browser terminals, as it last told (WEBPORT).
        std::map<std::string, uint16_t> m_peerWebPort;
        // Whether each paired computer will show a picture or a video (SHOW).
        std::map<std::string, bool> m_peerShow;
        // How hot each paired computer's CPU is, as it last told (CPUTEMP).
        std::map<std::string, int> m_peerCpuTemp;
        std::map<std::string, std::vector<PeerLink>> m_peerLinks;
        // The model on each paired computer's CPU prism, as it last told (PRISMMODEL).
        std::map<std::string, std::string> m_peerPrismModel;
        // The jobs running here (by their board key), when each started, and when they were last redrawn.
        struct LocalGenJob
        {
            PeerGenJob job;
            double startedAt{};
        };
        std::map<std::string, LocalGenJob> m_localGen;
        // The jobs running here as one view: the one that has run longest, and the others.
        std::vector<PeerGenJob> LocalGenJobs(bool withLines) const;
        // Detached jobs waiting here, and the ones the bricks name (oldest first, at most MaxQueuedJobsTold).
        int m_localQueued{};
        std::vector<PeerQueuedJob> m_localQueue;
        double m_localGenDrawn{};
        // This computer's workers, and when they were asked for.
        std::vector<PeerWorker> m_localWorkers;
        double m_localWorkersAt{};
        bool m_localWorkersAsking{};
    };
}
