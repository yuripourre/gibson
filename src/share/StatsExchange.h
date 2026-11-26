#pragma once

// Live stats between paired computers: asking them for theirs while our
// window shows, and sending ours to those that ask (rate limited). Main
// thread, except SharedFrame(), which control readers call.

#include "LinkRegistry.h"
#include "Peer.h"

#include <glib.h>

#include <atomic>
#include <functional>
#include <mutex>
#include <optional>
#include <vector>

namespace Gibson
{
    // Stats go to a watcher at most this often.
    constexpr double MinStatsIntervalSeconds = 2.0;

    class StatsExchange
    {
    public:
        // `watchedChanged` hears whether any computer is watching us.
        StatsExchange(LinkRegistry& links, std::function<void(bool)> watchedChanged);
        ~StatsExchange();
        StatsExchange(const StatsExchange&) = delete;
        StatsExchange& operator=(const StatsExchange&) = delete;

        // Our window is showing: ask paired computers to send theirs.
        void SetWatching(bool watching);
        bool Watching() const { return m_watching; }
        void SetLocalStats(const PeerStats& stats);
        bool BeingWatched() const { return m_lastWatched; }
        // Recomputes whether anyone watches, after a subscription changed.
        void CheckWatched();

        // Our numbers as a STATS frame, for a computer that just subscribed.
        std::optional<Fields> SharedFrame() const;

        // The generation jobs running here (or none): the one that has run
        // longest, and those beside it. Sent to watchers as GENJOB frames: at
        // once when one starts or ends, at most every MinStatsIntervalSeconds
        // while they report progress. Each one's `elapsed` is as of now.
        void SetGenJob(const PeerGenJob& job, const std::vector<PeerGenJob>& others = {});
        // The running jobs as a GENJOB frame, for a computer that just subscribed
        // (idle, too, once the limit is set, so it knows how many could run).
        std::optional<Fields> SharedGenFrame() const;

        // This computer's generation workers, sent to watchers (WORKERS) when
        // they change and to each computer that subscribes.
        void SetWorkers(const std::vector<PeerWorker>& workers);
        std::optional<Fields> SharedWorkersFrame() const;

        // Who listens on this computer's ports, sent to watchers (PORTNAMES)
        // when it changes and to each computer that subscribes.
        void SetPortNames(const std::vector<PeerPortName>& names);
        std::optional<Fields> SharedPortNamesFrame() const;

        // Where this computer serves its browser terminals (WEBPORT), 0 when it does not:
        // sent to watchers when it changes and to each computer that subscribes.
        void SetWebPort(uint16_t port);
        std::optional<Fields> SharedWebPortFrame() const;
        // This computer will open a dropped picture or video fullscreen (SHOW).
        // Sent to watchers when it changes, and to each one that subscribes while it is on.
        void SetShow(bool on);
        std::optional<Fields> SharedShowFrame() const;
        // How hot this computer's CPU is (CPUTEMP), 0 when it cannot tell: sent to
        // watchers when it changes, and to each one when it starts watching.
        void SetCpuTemp(int celsius);
        std::optional<Fields> SharedCpuTempFrame() const;
        // This computer's network interfaces (NETLINKS): sent to the watchers when
        // they change, and to each new one.
        void SetNetLinks(std::vector<PeerLink> links);
        std::optional<Fields> SharedNetLinksFrame() const;

        // The key of the model on this computer's CPU prism (PRISMMODEL),
        // empty for a plain one: sent to watchers when it changes, and to each
        // computer that subscribes, none or not, so one that knew another forgets it.
        void SetPrismModel(const std::string& key);
        Fields SharedPrismModelFrame() const;
        std::string PrismModel() const;

    private:
        void PushStats();
        void PushGenJob(bool now);
        Fields GenFrame() const;

        LinkRegistry& m_links;
        std::function<void(bool)> m_watchedChanged;
        std::atomic<bool> m_watching{false};
        PeerStats m_localStats;
        double m_lastStatsPush{};
        guint m_timer{};
        bool m_lastWatched{};
        mutable std::mutex m_mutex;
        PeerStats m_shared;
        // The jobs (their elapsed as of m_genSetAt), under m_mutex.
        PeerGenJob m_gen;
        std::vector<PeerGenJob> m_genOthers;
        double m_genSetAt{};
        double m_lastGenPush{};
        guint m_genTimer{};
        // Under m_mutex.
        std::vector<PeerWorker> m_workers;
        std::vector<PeerPortName> m_portNames;
        uint16_t m_webPort{};
        bool m_show{};
        int m_cpuTemp{};
        std::vector<PeerLink> m_netLinks;
        std::string m_prismModel;
    };
}
