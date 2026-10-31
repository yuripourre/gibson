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

    private:
        void PushStats();

        LinkRegistry& m_links;
        std::function<void(bool)> m_watchedChanged;
        std::atomic<bool> m_watching{false};
        PeerStats m_localStats;
        double m_lastStatsPush{};
        guint m_timer{};
        bool m_lastWatched{};
        mutable std::mutex m_mutex;
        PeerStats m_shared;
    };
}
