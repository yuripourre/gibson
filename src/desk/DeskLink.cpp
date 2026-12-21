#include "DeskLink.h"

#include "Transport.h"

#include <glib.h>

namespace Gibson::Desk
{
    void OnMain(std::weak_ptr<int> alive, std::function<void()> work)
    {
        struct Job
        {
            std::weak_ptr<int> alive;
            std::function<void()> work;
        };
        g_idle_add_full(
            G_PRIORITY_DEFAULT,
            [](gpointer data) -> gboolean {
                auto* job = static_cast<Job*>(data);
                if (!job->alive.expired())
                {
                    job->work();
                }
                return G_SOURCE_REMOVE;
            },
            new Job{std::move(alive), std::move(work)}, [](gpointer data) { delete static_cast<Job*>(data); });
    }

    std::unique_ptr<Channel> LocalChannel(int fd)
    {
        auto channel = std::make_unique<Channel>(MakeLocalTransport(fd), std::string(), std::string());
        channel->SetIdleForever();
        return channel;
    }

    bool ReadMessage(Channel& channel, Message& message)
    {
        Fields fields;
        if (!channel.ReadFrame(fields))
        {
            return false;
        }
        size_t bodyBytes = 0;
        std::optional<Message> parsed = ParseHeader(fields, bodyBytes);
        if (!parsed)
        {
            return false;
        }
        parsed->body.resize(bodyBytes);
        if (bodyBytes > 0 && !channel.ReadExactly(parsed->body.data(), bodyBytes))
        {
            return false;
        }
        message = std::move(*parsed);
        return true;
    }

    bool WriteMessage(Channel& channel, const Message& message)
    {
        const std::string bytes = EncodeMessage(message);
        return channel.WriteAll(bytes.data(), bytes.size());
    }

    Link::Link(std::unique_ptr<Channel> channel, std::function<void(Message)> onMessage, std::function<void()> onClosed)
        : m_channel{std::move(channel)}
        , m_onMessage{std::move(onMessage)}
        , m_onClosed{std::move(onClosed)}
    {
        m_reader = std::thread([this] { Read(); });
        m_writer = std::thread([this] { Write(); });
    }

    Link::~Link()
    {
        m_alive.reset();
        Close();
        m_reader.join();
        m_writer.join();
    }

    void Link::Send(Message message)
    {
        std::string bytes = EncodeMessage(message);
        {
            std::lock_guard lock{m_mutex};
            if (m_stop)
            {
                return;
            }
            m_queue.push_back(std::move(bytes));
        }
        m_wake.notify_one();
    }

    void Link::Close()
    {
        {
            std::lock_guard lock{m_mutex};
            m_stop = true;
        }
        m_wake.notify_all();
        m_channel->Close();
    }

    void Link::Read()
    {
        Message message;
        while (ReadMessage(*m_channel, message))
        {
            // Copies: a handler may drop the link it is called from.
            OnMain(m_alive, [handler = m_onMessage, message = std::move(message)]() mutable { handler(std::move(message)); });
            message = {};
        }
        Close();
        OnMain(m_alive, [handler = m_onClosed] { handler(); });
    }

    void Link::Write()
    {
        for (;;)
        {
            std::string bytes;
            {
                std::unique_lock lock{m_mutex};
                m_wake.wait(lock, [this] { return m_stop || !m_queue.empty(); });
                if (m_queue.empty())
                {
                    return;
                }
                bytes = std::move(m_queue.front());
                m_queue.pop_front();
            }
            if (!m_channel->WriteAll(bytes.data(), bytes.size()))
            {
                Close();
                return;
            }
        }
    }
}
