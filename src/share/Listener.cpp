#include "Listener.h"

#include "LocalApi.h"

#include <chrono>

namespace Gibson
{
    namespace
    {
        constexpr int PollMs = 200;
    }

    Listener::~Listener()
    {
        Stop();
    }

    bool Listener::Start(const Identity& identity, Handler handler, const std::string& path)
    {
        Stop();
        m_identity = &identity;
        m_handler = std::move(handler);
        m_path = path;
        m_listener = ListenPrivate(path);
        if (m_listener < 0)
        {
            return false;
        }
        m_stop = false;
        m_thread = std::thread([this] { Serve(); });
        return true;
    }

    void Listener::Stop()
    {
        if (m_thread.joinable())
        {
            m_stop = true;
            m_thread.join();
        }
        if (m_listener >= 0)
        {
            CloseLocal(m_listener);
            m_listener = -1;
            UnlinkLocal(m_path);
        }
        // End the connections that are mid-way (a read on a shut socket returns at once), then wait for
        // their threads: they use this Listener, the identity and the handler, which must outlive them.
        std::unique_lock lock(m_mutex);
        for (const int fd : m_open)
        {
            ShutdownLocal(fd);
        }
        m_idle.wait_for(lock, std::chrono::milliseconds(StopWaitMs), [this] { return m_total == 0; });
    }

    void Listener::Serve()
    {
        while (!m_stop)
        {
            if (WaitLocal(m_listener, PollMs) <= 0)
            {
                continue;
            }
            const int fd = AcceptLocal(m_listener);
            if (fd < 0)
            {
                continue;
            }
            // Only this user: the socket's mode says so already, and this says it again.
            if (!FromThisUser(fd))
            {
                CloseLocal(fd);
                continue;
            }
            {
                std::lock_guard lock(m_mutex);
                // Past the cap the connection is refused here, before it costs a thread.
                if (m_total >= MaxConnections)
                {
                    CloseLocal(fd);
                    continue;
                }
                ++m_total;
                m_open.insert(fd);
            }
            std::thread([this, fd] { Handle(fd); }).detach();
        }
    }

    void Listener::Handle(int fd)
    {
        std::unique_ptr<Channel> channel(Channel::Accept(MakeLocalTransport(fd), *m_identity));
        std::string address;
        if (channel)
        {
            address = channel->PeerAddress();
            if (Enter(address))
            {
                try
                {
                    m_handler(*channel, address);
                }
                catch (...)
                {
                    // One connection's failure must not take the process down.
                }
                Leave(address);
            }
        }
        {
            // Out of the set before the channel closes the descriptor, so Stop never shuts a reused one.
            std::lock_guard lock(m_mutex);
            m_open.erase(fd);
        }
        channel.reset();
        std::lock_guard lock(m_mutex);
        --m_total;
        m_idle.notify_all();
    }

    // Counts a connection against its address's share; the total was counted (and capped) as it was accepted.
    bool Listener::Enter(const std::string& address)
    {
        std::lock_guard lock(m_mutex);
        if (m_perAddress[address] >= MaxConnectionsPerAddress)
        {
            return false;
        }
        ++m_perAddress[address];
        return true;
    }

    void Listener::Leave(const std::string& address)
    {
        std::lock_guard lock(m_mutex);
        if (--m_perAddress[address] <= 0)
        {
            m_perAddress.erase(address);
        }
    }
}
