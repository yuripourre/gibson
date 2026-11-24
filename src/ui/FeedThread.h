#pragma once

// A worker thread for a feed that is on only while asked (network devices,
// Wi-Fi networks): it runs `work` until stopped, and hands what it finds to
// the main loop, where nothing arrives once it has been stopped. Stopping
// does not wait for it: a name lookup can block for seconds, and the window
// must not. So `work` touches only its own data, and reaches the app through
// `deliver` alone.

#include <functional>
#include <memory>

namespace Gibson
{
    class FeedThread
    {
    public:
        // Runs `fn` on the main loop, unless the thread was stopped by then.
        using Deliver = std::function<void(std::function<void()> fn)>;
        // Waits up to `seconds`; false once the thread is to stop.
        using Wait = std::function<bool(int seconds)>;
        using Stopping = std::function<bool()>;
        using Work = std::function<void(const Wait& wait, const Stopping& stopping, const Deliver& deliver)>;

        FeedThread() = default;
        ~FeedThread();
        FeedThread(const FeedThread&) = delete;
        FeedThread& operator=(const FeedThread&) = delete;

        // Stops one running first.
        void Start(Work work);
        // Tells the thread to end (it does at its next wait), and from now on
        // drops what it delivers. On the main loop.
        void Stop();
        bool Running() const { return m_state != nullptr; }

        struct State;

    private:
        std::shared_ptr<State> m_state;
    };
}
