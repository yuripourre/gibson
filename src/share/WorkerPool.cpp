#include "WorkerPool.h"

#include <glib.h>

#include <chrono>
#include <thread>

namespace Gibson
{
    void WorkerPool::Post(std::function<void()> work) const
    {
        struct Job
        {
            std::weak_ptr<int> alive;
            std::function<void()> work;
        };
        auto* job = new Job{m_alive, std::move(work)};
        g_main_context_invoke_full(
            nullptr, G_PRIORITY_DEFAULT,
            [](gpointer data) -> gboolean {
                auto* job = static_cast<Job*>(data);
                if (job->alive.lock())
                {
                    job->work();
                }
                delete job;
                return G_SOURCE_REMOVE;
            },
            job, nullptr);
    }

    void WorkerPool::Spawn(std::function<void()> work)
    {
        Enter();
        std::thread([this, work = std::move(work)] {
            work();
            Leave();
        }).detach();
    }

    void WorkerPool::Enter()
    {
        std::lock_guard lock(m_mutex);
        ++m_workers;
    }

    void WorkerPool::Leave()
    {
        std::lock_guard lock(m_mutex);
        --m_workers;
        m_done.notify_all();
    }

    void WorkerPool::Close()
    {
        m_stopping = true;
        m_alive.reset();
    }

    void WorkerPool::Wait(int seconds)
    {
        std::unique_lock lock(m_mutex);
        m_done.wait_for(lock, std::chrono::seconds(seconds), [&] { return m_workers == 0; });
    }
}
