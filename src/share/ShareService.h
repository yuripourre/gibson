#pragma once

// Other Gibsons on the network, from this one's side: it announces itself,
// hears the others, pairs with them, keeps a connection to each paired one
// for live stats and goodbyes, and moves files. Created and used on the main
// thread; its network work runs on worker threads and reports back through
// the main loop.

#include "Channel.h"
#include "Identity.h"
#include "Listener.h"
#include "Net.h"
#include "PeerBook.h"
#include "PeerTable.h"
#include "ShareFs.h"

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <vector>

namespace Gibson
{
    // Beacons: bursts at start (seconds after), then keepalives with jitter.
    constexpr unsigned AnnounceBurstMs[] = {0, 1000, 3000};
    constexpr double KeepaliveJitter = 0.2;
    // Answers to a query wait up to this long, so a crowd does not all answer at once.
    constexpr unsigned QueryReplyJitterMs = 500;
    constexpr double QueryReplyMinGapSeconds = 1.0;
    // Stats go to a watcher at most this often.
    constexpr double MinStatsIntervalSeconds = 2.0;
    constexpr unsigned DialTickMs = 2000;
    // Pairing prompts expire; a declined peer waits; and only so many prompts a minute.
    constexpr int PairPromptSeconds = 60;
    constexpr double DeclineCooldownSeconds = 120;
    constexpr int MaxPromptsPerMinute = 4;
    constexpr int MaxListItems = 2000;
    constexpr int MaxFilesPerSend = 10000;
    constexpr uint64_t MaxCacheBytes = 1024ull * 1024 * 1024;

    struct PairPrompt
    {
        std::string fingerprint;
        std::string name;
        std::string code;
    };

    struct RemoteItem
    {
        std::string name;
        bool directory{};
        uint64_t size{};
        double mtime{};
    };

    struct RemoteListing
    {
        bool ok{};
        std::string error;
        std::vector<RemoteItem> items;
    };

    // How pairing went, as the one who asked sees it.
    struct PairProgress
    {
        // Shown on both screens; set when the peer has been asked.
        std::string code;
        bool finished{};
        bool accepted{};
        std::string error;
    };

    struct SendProgress
    {
        // 0..1.
        float fraction{};
        std::string current;
        int filesDone{};
        int filesTotal{};
        bool finished{};
        bool ok{};
        std::string error;
        // On a drop's last callback: it emptied the line of sends to that
        // computer, with how many files went over in all, and how many drops failed.
        bool queueDone{};
        int queueFiles{};
        int queueFailures{};
    };

    struct ShareSettings
    {
        // Where identity and peers.ini live, and the folder that is shared.
        std::string dataFolder;
        std::string peersFile;
        std::string shareFolder;
        std::string cacheFolder;
        // Several instances on one machine, for tests: loopback counts as a network.
        bool testMode{};
    };

    struct ShareCallbacks
    {
        // The doors changed.
        std::function<void(std::vector<PeerView>)> peersChanged;
        // A stranger wants to pair; call `answer(true)` to accept.
        std::function<void(const PairPrompt&, std::function<void(bool)> answer)> askPairing;
        // Someone sent files into our share.
        std::function<void(const std::string& sender, int count, const std::string& folder)> received;
        // Whether any paired machine is watching our stats.
        std::function<void(bool)> watchedChanged;
        // A peer's shared folder changed.
        std::function<void(const std::string& fingerprint)> shareChanged;
    };

    class ShareService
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

        const std::string& Fingerprint() const { return m_identity.Fingerprint(); }
        const std::string& SelfName() const { return m_selfName; }
        const std::string& ShareFolder() const { return m_settings.shareFolder; }
        const std::string& CacheFolder() const { return m_settings.cacheFolder; }
        // The doors: this machine first, then the others.
        std::vector<PeerView> Peers() const;
        bool IsPaired(const std::string& fingerprint) const;

        // Our world is on screen, so ask paired machines for their stats.
        void SetWatching(bool watching);
        void SetLocalStats(const PeerStats& stats);
        bool BeingWatched() const;

        // Pairing: asks the peer, shows `progress` (the code first, then the result).
        void Pair(const std::string& fingerprint, std::function<void(const PairProgress&)> progress);
        void Forget(const std::string& fingerprint);
        void Block(const std::string& fingerprint);

        void List(const std::string& fingerprint, const std::string& relative, std::function<void(RemoteListing)> done);
        // Downloads into the cache; `done` gets the local path or an error.
        void Fetch(const std::string& fingerprint, const std::string& relative, std::function<void(bool ok, const std::string& pathOrError)> done);
        // Sends files and folders; `progress` runs on the main thread until finished.
        void Send(const std::string& fingerprint, std::vector<std::string> paths, std::function<void(const SendProgress&)> progress);

        // Test hooks.
        uint16_t Port() const { return m_port; }
        void ForgetAddressesForTests();

    private:
        struct Link;
        struct PendingPair;
        struct SendQueue;
        // What the door shows of the sends to one computer.
        struct SendStatus
        {
            float fraction{};
            std::string current;
            int filesDone{}, filesTotal{}, queued{};
            std::vector<std::string> waiting;
        };

        // Main thread.
        void Post(std::function<void()> work);
        void Publish();
        void OpenBeacons();
        void SendBeacon(const Beacon& beacon, uint32_t address);
        void BroadcastBeacon(bool query, bool goodbye, bool asleep);
        void AnnounceBurst();
        void ScheduleKeepalive();
        void OnDatagram();
        void HandleBeacon(const Beacon& beacon, uint32_t address);
        void DialTick();
        void Dial(const std::string& fingerprint);
        void PushStats();
        void SendAll(const Fields& fields);
        void WatchSleep();
        void TakeSleepLock();
        void OnSleep(bool starting);
        void WatchShareFolder();
        void BumpGeneration();
        void CheckWatched();
        void SaveBook();

        // Worker threads.
        void HandleConnection(Channel& channel, const std::string& address);
        void RunControl(Channel& channel, bool outgoing);
        void HandlePair(Channel& channel, const Fields& request, const std::string& address);
        void HandleBulk(Channel& channel, Fields request);
        bool Paired(const std::string& fingerprint) const;
        std::string PairedName(const std::string& fingerprint) const;
        void AddPaired(const std::string& fingerprint, const std::string& name, const std::string& address);
        void TrackChannel(Channel* channel, bool add);

        void Spawn(std::function<void()> work);
        void RunSendQueue(const std::string& fingerprint, const std::shared_ptr<SendQueue>& queue, const std::string& address, uint16_t port);
        void PostSendStatus(const std::string& fingerprint, const std::shared_ptr<SendQueue>& queue);
        // The computer left or was forgotten: what is queued for it will not go.
        void CancelSending(const std::string& fingerprint);
        // A received file changed the share: tell the watchers (worker threads).
        void BumpGenerationFromWorker();

        ShareSettings m_settings;
        ShareCallbacks m_callbacks;
        Identity m_identity;
        ShareFs m_fs;
        Listener m_listener;
        std::string m_selfName;
        uint16_t m_port{};
        bool m_running{};
        bool m_goodbyeSent{};
        std::atomic<bool> m_watching{false};
        std::shared_ptr<int> m_alive{std::make_shared<int>(0)};
        std::atomic<bool> m_stopping{false};
        std::atomic<uint64_t> m_cacheBytes{0};

        // Main thread only.
        PeerTable m_table;
        std::vector<Iface> m_ifaces;
        GSocket* m_udp{};
        GSource* m_udpSource{};
        guint m_keepaliveTimer{};
        guint m_dialTimer{};
        guint m_statsTimer{};
        guint m_networkSignal{};
        unsigned m_burstGeneration{};
        std::map<std::string, double> m_lastReply;
        PeerStats m_localStats;
        double m_lastStatsPush{};
        std::map<std::string, SendStatus> m_progress;
        GFileMonitor* m_shareMonitor{};
        guint m_generationTimer{};
        std::atomic<uint32_t> m_generation{1};
        GCancellable* m_cancel{};
        GDBusConnection* m_system{};
        guint m_sleepSubscription{};
        int m_sleepLock{-1};
        bool m_lastWatched{};

        // Shared with worker threads.
        mutable std::mutex m_bookMutex;
        PeerBook m_book;
        std::mutex m_linkMutex;
        std::map<std::string, std::shared_ptr<Link>> m_links;
        std::set<std::string> m_subscribers;
        std::mutex m_statsMutex;
        PeerStats m_sharedStats;
        std::mutex m_channelMutex;
        std::set<Channel*> m_channels;
        std::mutex m_promptMutex;
        std::deque<double> m_promptTimes;
        std::map<std::string, double> m_cooldown;
        bool m_promptPending{};
        std::mutex m_sendMutex;
        std::map<std::string, std::shared_ptr<SendQueue>> m_sendQueues;
        std::mutex m_workMutex;
        std::condition_variable m_workDone;
        int m_workers{};
    };
}
