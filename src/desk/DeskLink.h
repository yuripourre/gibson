#pragma once

// One end of the desk link (DeskWire.h): a reader thread that hands each message to the
// main loop, and a writer thread that sends what is queued, so neither side's main loop
// ever waits on the other.

#include "Channel.h"
#include "DeskWire.h"
#include "WorkerPool.h"

#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>

namespace Gibson::Desk
{
    class Link
    {
    public:
        // `onMessage` and then, once, `onClosed` run on the main thread, never after the link is gone.
        Link(std::unique_ptr<Channel> channel, std::function<void(Message)> onMessage, std::function<void()> onClosed);
        // Closes it and waits for its threads.
        ~Link();
        Link(const Link&) = delete;
        Link& operator=(const Link&) = delete;

        // From any thread; in order.
        void Send(Message message);
        // Ends the connection: onClosed follows.
        void Close();
        bool Closed() const { return m_channel->Closed(); }

    private:
        void Read();
        void Write();

        std::unique_ptr<Channel> m_channel;
        std::function<void(Message)> m_onMessage;
        std::function<void()> m_onClosed;
        std::shared_ptr<int> m_alive{std::make_shared<int>(0)};
        std::mutex m_mutex;
        std::condition_variable m_wake;
        std::deque<std::string> m_queue;
        bool m_stop{};
        std::thread m_reader;
        std::thread m_writer;
    };

    // Runs `work` on the thread iterating the main loop, at its next turn (never in the caller), unless `alive`
    // has expired by then. WorkerPool::Post runs work at once on a thread that can take the idle main context.
    void OnMain(std::weak_ptr<int> alive, std::function<void()> work);

    // A channel over a connected local socket (no handshake: the socket is this user's own).
    std::unique_ptr<Channel> LocalChannel(int fd);
    // Reads one whole message (frame and body) from `channel`; false when it ended or is not one.
    bool ReadMessage(Channel& channel, Message& message);
    bool WriteMessage(Channel& channel, const Message& message);
}
