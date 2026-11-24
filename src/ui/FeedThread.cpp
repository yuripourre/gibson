#include "FeedThread.h"

#include <glib.h>

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace Gibson
{
    struct FeedThread::State
    {
        std::mutex mu;
        std::condition_variable cv;
        bool stop{false};
    };

    namespace
    {
        struct Delivery
        {
            std::shared_ptr<FeedThread::State> state;
            std::function<void()> fn;
        };
    }

    FeedThread::~FeedThread()
    {
        Stop();
    }

    void FeedThread::Start(Work work)
    {
        Stop();
        auto state = std::make_shared<State>();
        m_state = state;
        std::thread([state, work = std::move(work)] {
            const Wait wait = [state](int seconds) {
                std::unique_lock lock(state->mu);
                state->cv.wait_for(lock, std::chrono::seconds(seconds), [&] { return state->stop; });
                return !state->stop;
            };
            const Stopping stopping = [state] {
                std::lock_guard lock(state->mu);
                return state->stop;
            };
            const Deliver deliver = [state](std::function<void()> fn) {
                auto* delivery = new Delivery{state, std::move(fn)};
                const guint id = g_idle_add(
                    [](gpointer data) -> gboolean {
                        std::unique_ptr<Delivery> held(static_cast<Delivery*>(data));
                        bool stopped = false;
                        {
                            std::lock_guard lock(held->state->mu);
                            stopped = held->state->stop;
                        }
                        if (!stopped)
                        {
                            held->fn();
                        }
                        return G_SOURCE_REMOVE;
                    },
                    delivery);
                if (id == 0)
                {
                    delete delivery;
                }
            };
            work(wait, stopping, deliver);
        }).detach();
    }

    void FeedThread::Stop()
    {
        if (m_state)
        {
            {
                std::lock_guard lock(m_state->mu);
                m_state->stop = true;
            }
            m_state->cv.notify_all();
        }
        m_state.reset();
    }
}
