#include "StatsExchange.h"

#include "Generation.h"
#include "ShareClock.h"

#include <algorithm>

namespace Gibson
{
    namespace
    {
        constexpr double MillisecondsPerSecond = 1000;
    }

    StatsExchange::StatsExchange(LinkRegistry& links, std::function<void(bool)> watchedChanged)
        : m_links{links}
        , m_watchedChanged{std::move(watchedChanged)}
    {
    }

    StatsExchange::~StatsExchange()
    {
        if (m_timer != 0)
        {
            g_source_remove(m_timer);
        }
        if (m_genTimer != 0)
        {
            g_source_remove(m_genTimer);
        }
    }

    void StatsExchange::SetWatching(bool watching)
    {
        if (m_watching.exchange(watching) == watching)
        {
            return;
        }
        m_links.SendAll({watching ? "SUBSCRIBE" : "UNSUBSCRIBE"});
    }

    void StatsExchange::CheckWatched()
    {
        const bool any = m_links.HasSubscribers();
        if (any == m_lastWatched)
        {
            return;
        }
        m_lastWatched = any;
        if (m_watchedChanged)
        {
            m_watchedChanged(any);
        }
        if (any)
        {
            PushStats();
        }
    }

    void StatsExchange::SetLocalStats(const PeerStats& stats)
    {
        if (m_localStats == stats && m_localStats.known)
        {
            return;
        }
        m_localStats = stats;
        m_localStats.known = true;
        {
            std::lock_guard lock(m_mutex);
            m_shared = m_localStats;
        }
        PushStats();
    }

    void StatsExchange::SetGenJob(const PeerGenJob& job)
    {
        bool changedState = false;
        {
            std::lock_guard lock(m_mutex);
            changedState = job.running != m_gen.running || job.label != m_gen.label || job.worker != m_gen.worker || job.queued != m_gen.queued;
            if (job.running && changedState)
            {
                // A detached job Gibson found running when it started has been at it a while.
                m_genStarted = Now() - std::max(0.0, job.elapsed);
            }
            m_gen = job;
        }
        PushGenJob(changedState);
    }

    Fields StatsExchange::GenFrame() const
    {
        std::lock_guard lock(m_mutex);
        PeerGenJob job = m_gen;
        job.elapsed = job.running ? std::max(0.0, Now() - m_genStarted) : 0;
        return EncodeGenJob(job);
    }

    void StatsExchange::SetWorkers(const std::vector<PeerWorker>& workers)
    {
        {
            std::lock_guard lock(m_mutex);
            if (m_workers == workers)
            {
                return;
            }
            m_workers = workers;
        }
        m_links.SendToSubscribers(EncodeGenWorkers(workers));
    }

    std::optional<Fields> StatsExchange::SharedWorkersFrame() const
    {
        std::lock_guard lock(m_mutex);
        if (m_workers.empty())
        {
            return std::nullopt;
        }
        return EncodeGenWorkers(m_workers);
    }

    std::optional<Fields> StatsExchange::SharedGenFrame() const
    {
        {
            std::lock_guard lock(m_mutex);
            if (!m_gen.running)
            {
                return std::nullopt;
            }
        }
        return GenFrame();
    }

    void StatsExchange::PushGenJob(bool now)
    {
        const double wait = now ? 0 : m_lastGenPush + MinStatsIntervalSeconds - Now();
        if (wait > 0)
        {
            if (m_genTimer == 0)
            {
                m_genTimer = g_timeout_add(static_cast<guint>(wait * MillisecondsPerSecond) + 1, [](gpointer data) -> gboolean {
                    auto* self = static_cast<StatsExchange*>(data);
                    self->m_genTimer = 0;
                    self->PushGenJob(true);
                    return G_SOURCE_REMOVE;
                }, this);
            }
            return;
        }
        m_lastGenPush = Now();
        m_links.SendToSubscribers(GenFrame());
    }

    std::optional<Fields> StatsExchange::SharedFrame() const
    {
        std::lock_guard lock(m_mutex);
        if (!m_shared.known)
        {
            return std::nullopt;
        }
        return EncodeStats(m_shared);
    }

    void StatsExchange::PushStats()
    {
        if (!m_lastWatched || !m_localStats.known)
        {
            return;
        }
        const double wait = m_lastStatsPush + MinStatsIntervalSeconds - Now();
        if (wait > 0)
        {
            if (m_timer == 0)
            {
                m_timer = g_timeout_add(static_cast<guint>(wait * MillisecondsPerSecond) + 1, [](gpointer data) -> gboolean {
                    auto* self = static_cast<StatsExchange*>(data);
                    self->m_timer = 0;
                    self->PushStats();
                    return G_SOURCE_REMOVE;
                }, this);
            }
            return;
        }
        m_lastStatsPush = Now();
        m_links.SendToSubscribers(EncodeStats(m_localStats));
    }
}
