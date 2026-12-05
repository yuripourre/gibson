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

    namespace
    {
        // What makes watchers hear at once rather than at the next tick: a job starting, ending or changing hands.
        bool Shape(const PeerGenJob& a, const PeerGenJob& b)
        {
            return a.running == b.running && a.label == b.label && a.worker == b.worker && a.queued == b.queued && a.limit == b.limit && a.id == b.id &&
                   a.line == b.line;
        }
    }

    void StatsExchange::SetGenJob(const PeerGenJob& job, const std::vector<PeerGenJob>& others)
    {
        bool changedState = false;
        {
            std::lock_guard lock(m_mutex);
            changedState = !Shape(job, m_gen) || others.size() != m_genOthers.size();
            for (size_t i = 0; !changedState && i < others.size(); ++i)
            {
                changedState = !Shape(others[i], m_genOthers[i]);
            }
            m_gen = job;
            m_genOthers = job.running ? others : std::vector<PeerGenJob>{};
            m_genSetAt = Now();
        }
        PushGenJob(changedState);
    }

    Fields StatsExchange::GenFrame() const
    {
        std::lock_guard lock(m_mutex);
        const double since = std::max(0.0, Now() - m_genSetAt);
        PeerGenJob job = m_gen;
        job.elapsed = job.running ? std::max(0.0, job.elapsed) + since : 0;
        std::vector<PeerGenJob> others = m_genOthers;
        for (PeerGenJob& other : others)
        {
            other.elapsed = std::max(0.0, other.elapsed) + since;
        }
        return EncodeGenJob(job, others);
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

    void StatsExchange::SetPortNames(const std::vector<PeerPortName>& names)
    {
        {
            std::lock_guard lock(m_mutex);
            if (m_portNames == names)
            {
                return;
            }
            m_portNames = names;
        }
        m_links.SendToSubscribers(EncodePortNames(names));
    }

    std::optional<Fields> StatsExchange::SharedPortNamesFrame() const
    {
        std::lock_guard lock(m_mutex);
        if (m_portNames.empty())
        {
            return std::nullopt;
        }
        return EncodePortNames(m_portNames);
    }

    void StatsExchange::SetWebPort(uint16_t port)
    {
        {
            std::lock_guard lock(m_mutex);
            if (m_webPort == port)
            {
                return;
            }
            m_webPort = port;
        }
        m_links.SendToSubscribers(EncodeWebPort(port));
    }

    void StatsExchange::SetCpuTemp(int celsius)
    {
        {
            std::lock_guard lock(m_mutex);
            if (m_cpuTemp == celsius)
            {
                return;
            }
            m_cpuTemp = celsius;
        }
        m_links.SendToSubscribers(EncodeCpuTemp(celsius));
    }

    std::optional<Fields> StatsExchange::SharedCpuTempFrame() const
    {
        std::lock_guard lock(m_mutex);
        if (m_cpuTemp == 0)
        {
            return std::nullopt;
        }
        return EncodeCpuTemp(m_cpuTemp);
    }

    void StatsExchange::SetNetLinks(std::vector<PeerLink> links)
    {
        {
            std::lock_guard lock(m_mutex);
            if (m_netLinks == links)
            {
                return;
            }
            m_netLinks = links;
        }
        m_links.SendToSubscribers(EncodeNetLinks(links));
    }

    std::optional<Fields> StatsExchange::SharedNetLinksFrame() const
    {
        std::lock_guard lock(m_mutex);
        if (m_netLinks.empty())
        {
            return std::nullopt;
        }
        return EncodeNetLinks(m_netLinks);
    }

    void StatsExchange::SetPrismModel(const std::string& key)
    {
        {
            std::lock_guard lock(m_mutex);
            if (m_prismModel == key)
            {
                return;
            }
            m_prismModel = key;
        }
        m_links.SendToSubscribers(EncodePrismModel(key));
    }

    Fields StatsExchange::SharedPrismModelFrame() const
    {
        std::lock_guard lock(m_mutex);
        return EncodePrismModel(m_prismModel);
    }

    std::string StatsExchange::PrismModel() const
    {
        std::lock_guard lock(m_mutex);
        return m_prismModel;
    }

    std::optional<Fields> StatsExchange::SharedWebPortFrame() const
    {
        std::lock_guard lock(m_mutex);
        if (m_webPort == 0)
        {
            return std::nullopt;
        }
        return EncodeWebPort(m_webPort);
    }

    void StatsExchange::SetShow(bool on)
    {
        {
            std::lock_guard lock(m_mutex);
            if (m_show == on)
            {
                return;
            }
            m_show = on;
        }
        m_links.SendToSubscribers(EncodeShow(on));
    }

    std::optional<Fields> StatsExchange::SharedShowFrame() const
    {
        std::lock_guard lock(m_mutex);
        if (!m_show)
        {
            return std::nullopt;
        }
        return EncodeShow(true);
    }

    std::optional<Fields> StatsExchange::SharedGenFrame() const
    {
        {
            std::lock_guard lock(m_mutex);
            // Idle, it still says how many jobs it may run (so its free slots show), once that is known.
            if (!m_gen.running && m_gen.limit <= 0)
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
