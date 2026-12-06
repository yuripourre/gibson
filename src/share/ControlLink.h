#pragma once

// One control connection: frames to send wait in a queue that a writer
// thread drains, so the main thread never blocks on a slow peer.

#include "Channel.h"

#include <condition_variable>
#include <deque>
#include <mutex>

namespace Gibson
{
    constexpr size_t MaxQueuedFrames = 64;

    class ControlLink
    {
    public:
        ControlLink(Channel& channel, bool outgoing)
            : m_outgoing{outgoing}
            , m_channel{&channel}
        {
        }

        // A link with no connection behind it: what a registry's tests (and nothing else) need.
        explicit ControlLink(bool outgoing)
            : m_outgoing{outgoing}
        {
        }

        bool Outgoing() const { return m_outgoing; }
        bool Done() const;

        void Enqueue(Fields fields);
        // True when everything queued has been written (or the link is over).
        bool Drained();
        // Lets the writer finish.
        void Stop();
        // Ends the link from outside: wakes the reader too.
        void Shut();
        // The writer thread's loop.
        void Write();
        // The reader is done with the channel.
        void Detach();

    private:
        mutable std::mutex m_mutex;
        std::condition_variable m_wake;
        std::deque<Fields> m_queue;
        bool m_outgoing{};
        bool m_done{};
        Channel* m_channel{};
    };
}
