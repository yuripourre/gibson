#pragma once

// The threading plumbing of the share package: counted detached worker
// threads, and a way for them to hand work back to the main loop that is
// dropped once the owner is gone.

#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <atomic>

namespace Gibson
{
    class WorkerPool
    {
    public:
        // Main loop: runs `work` on the main thread, unless the pool was closed.
        void Post(std::function<void()> work) const;
        // Runs `work` on a detached thread that Wait() accounts for.
        void Spawn(std::function<void()> work);
        // For threads started elsewhere (the listener's, a dial): count them.
        void Enter();
        void Leave();

        // Ends what Post delivers, and tells loops to stop.
        void Close();
        bool Stopping() const { return m_stopping; }
        // A guard for main-loop timers: expires when the pool is closed.
        std::weak_ptr<int> Alive() const { return m_alive; }
        // Blocks until no worker runs, or `seconds` pass.
        void Wait(int seconds);

    private:
        std::shared_ptr<int> m_alive{std::make_shared<int>(0)};
        std::atomic<bool> m_stopping{false};
        std::mutex m_mutex;
        std::condition_variable m_done;
        int m_workers{};
    };

    // Counts the current thread as a worker for its lifetime.
    class WorkerScope
    {
    public:
        explicit WorkerScope(WorkerPool& pool)
            : m_pool{pool}
        {
            m_pool.Enter();
        }
        ~WorkerScope() { m_pool.Leave(); }
        WorkerScope(const WorkerScope&) = delete;
        WorkerScope& operator=(const WorkerScope&) = delete;

    private:
        WorkerPool& m_pool;
    };
}
