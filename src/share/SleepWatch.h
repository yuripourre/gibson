#pragma once

// Knows when the machine is about to sleep (logind) and holds a delay lock,
// so there is a moment to say goodbye first. Main thread.

#include <gio/gio.h>

#include <functional>

namespace Gibson
{
    class SleepWatch
    {
    public:
        // `changed(true)` runs as sleep starts (the lock is let go after it
        // returns); `changed(false)` when the machine wakes.
        explicit SleepWatch(std::function<void(bool starting)> changed)
            : m_changed{std::move(changed)}
        {
        }
        ~SleepWatch();
        SleepWatch(const SleepWatch&) = delete;
        SleepWatch& operator=(const SleepWatch&) = delete;

        void Start();

    private:
        void TakeLock();
        void OnPrepare(bool starting);
        friend void DeliverSleep(SleepWatch* self, bool starting);

        std::function<void(bool)> m_changed;
        GDBusConnection* m_system{};
        GCancellable* m_cancel{};
        guint m_subscription{};
        int m_lock{-1};
        // PowerRegisterSuspendResumeNotification handle on Windows.
        void* m_power{};
    };
}
