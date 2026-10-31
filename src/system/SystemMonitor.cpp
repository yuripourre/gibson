#include "SystemMonitor.h"

#include "Advance.h"
#include "Sampler.h"

#include <gio/gio.h>

namespace Gibson
{
    // The probes and the files they read through, shared with a sample in
    // flight so they outlive the monitor if it goes first.
    struct SystemMonitor::Host
    {
        HostFiles files;
        Sampler sampler{MakeHostProbes(files)};
    };

    namespace
    {
        void SampleInThread(GTask* task, gpointer, gpointer data, GCancellable*)
        {
            auto& host = *static_cast<std::shared_ptr<SystemMonitor::Host>*>(data);
            auto* sample = new SystemSample{host->sampler.Read(g_get_monotonic_time())};
            g_task_return_pointer(task, sample, [](gpointer data) { delete static_cast<SystemSample*>(data); });
        }
    }

    SystemMonitor::~SystemMonitor()
    {
        // A sample still in flight finds the token gone and drops its result.
        m_token.reset();
        if (m_timer)
        {
            g_source_remove(m_timer);
        }
    }

    void SystemMonitor::Start(std::function<void(const SystemSnapshot&)> changed)
    {
        m_changed = std::move(changed);
        SetRunning(true);
    }

    void SystemMonitor::SetRunning(bool running)
    {
        if (running == m_running || !m_changed)
        {
            return;
        }
        m_running = running;
        if (running)
        {
            // Rates across a pause would be averages over the pause; start over.
            m_previous.reset();
            Sample();
            m_timer = g_timeout_add_seconds(1, &SystemMonitor::OnTimer, this);
        }
        else if (m_timer)
        {
            g_source_remove(m_timer);
            m_timer = 0;
        }
    }

    gboolean SystemMonitor::OnTimer(gpointer data)
    {
        static_cast<SystemMonitor*>(data)->Sample();
        return G_SOURCE_CONTINUE;
    }

    void SystemMonitor::Sample()
    {
        if (m_inFlight)
        {
            return;
        }
        m_inFlight = true;
        using Token = std::weak_ptr<SystemMonitor*>;
        GTask* task = g_task_new(nullptr, nullptr,
            [](GObject*, GAsyncResult* result, gpointer data) {
                auto* token = static_cast<Token*>(data);
                std::shared_ptr<SystemSample> sample{static_cast<SystemSample*>(g_task_propagate_pointer(G_TASK(result), nullptr))};
                if (auto alive = token->lock())
                {
                    SystemMonitor* self = *alive;
                    self->m_inFlight = false;
                    if (sample && self->m_running)
                    {
                        self->Ingest(std::move(sample));
                    }
                }
                delete token;
            },
            new Token{m_token});
        if (!m_host)
        {
            m_host = std::make_shared<Host>();
        }
        g_task_set_task_data(task, new std::shared_ptr<Host>{m_host}, [](gpointer data) { delete static_cast<std::shared_ptr<Host>*>(data); });
        g_task_run_in_thread(task, SampleInThread);
        g_object_unref(task);
    }

    void SystemMonitor::Ingest(std::shared_ptr<SystemSample> sample)
    {
        std::shared_ptr<SystemSample> previous = std::move(m_previous);
        m_previous = sample;
        if (!previous)
        {
            return;
        }
        m_snapshot = Advance(*previous, *sample);
        for (Disk& disk : m_snapshot.disks)
        {
            FillTrend& trend = m_trends[disk.path];
            trend.Add(sample->time, disk.used);
            disk.fullIn = trend.FullIn(sample->time, disk.used, disk.total);
        }
        m_hasSnapshot = true;
        m_changed(m_snapshot);
    }
}
