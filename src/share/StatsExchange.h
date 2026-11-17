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

        // The generation job running here (or none), sent to watchers as GENJOB
        // frames: at once when one starts or ends, at most every
        // MinStatsIntervalSeconds while it reports progress.
        void SetGenJob(const PeerGenJob& job);
        // The running job as a GENJOB frame, for a computer that just subscribed.
        std::optional<Fields> SharedGenFrame() const;

        // This computer's generation workers, sent to watchers (WORKERS) when
        // they change and to each computer that subscribes.
        void SetWorkers(const std::vector<PeerWorker>& workers);
        std::optional<Fields> SharedWorkersFrame() const;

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
        // The job (its elapsed counted from m_genStarted), under m_mutex.
        PeerGenJob m_gen;
        double m_genStarted{};
        double m_lastGenPush{};
        guint m_genTimer{};
        // Under m_mutex.
        std::vector<PeerWorker> m_workers;
    };
}
