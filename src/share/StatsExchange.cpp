#include "StatsExchange.h"

#include "ShareClock.h"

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
