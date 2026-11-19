#include "Listener.h"

#include <chrono>

namespace Gibson
{
    Listener::~Listener()
    {
        Stop();
    }

    uint16_t Listener::Start(const Identity& identity, Handler handler, uint16_t preferred)
    {
        Stop();
        m_identity = &identity;
        m_handler = std::move(handler);
        m_service = g_threaded_socket_service_new(MaxConnections);
        g_autoptr(GInetAddress) any = g_inet_address_new_any(G_SOCKET_FAMILY_IPV4);
        g_autoptr(GSocketAddress) effective = nullptr;
        // The preferred port first; when another program (or Gibson) holds it, any port.
        bool listening = false;
        for (const uint16_t port : {preferred, uint16_t{0}})
        {
            g_autoptr(GSocketAddress) address = g_inet_socket_address_new(any, port);
            listening = g_socket_listener_add_address(G_SOCKET_LISTENER(m_service), address, G_SOCKET_TYPE_STREAM, G_SOCKET_PROTOCOL_TCP, nullptr,
                &effective, nullptr);
            if (listening || port == 0)
            {
                break;
            }
        }
        if (!listening)
        {
            g_clear_object(&m_service);
            return 0;
        }
        g_signal_connect(m_service, "run", G_CALLBACK(OnRun), this);
        g_socket_service_start(m_service);
        return g_inet_socket_address_get_port(G_INET_SOCKET_ADDRESS(effective));
    }

    void Listener::Stop()
    {
        if (m_service != nullptr)
        {
            g_socket_service_stop(m_service);
            g_socket_listener_close(G_SOCKET_LISTENER(m_service));
            g_clear_object(&m_service);
        }
        // Let connections that are mid-way finish before what they use goes away.
        std::unique_lock lock(m_mutex);
        m_idle.wait_for(lock, std::chrono::milliseconds(StopWaitMs), [this] { return m_total == 0; });
    }

    bool Listener::Enter(const std::string& address)
    {
        std::lock_guard lock(m_mutex);
        if (m_total >= MaxConnections || m_perAddress[address] >= MaxConnectionsPerAddress)
        {
            return false;
        }
        ++m_total;
        ++m_perAddress[address];
        return true;
    }

    void Listener::Leave(const std::string& address)
    {
        std::lock_guard lock(m_mutex);
        --m_total;
        if (--m_perAddress[address] <= 0)
        {
            m_perAddress.erase(address);
        }
        m_idle.notify_all();
    }

    gboolean Listener::OnRun(GThreadedSocketService*, GSocketConnection* connection, GObject*, gpointer data)
    {
        auto* self = static_cast<Listener*>(data);
        std::string address;
        g_autoptr(GSocketAddress) remote = g_socket_connection_get_remote_address(connection, nullptr);
        if (remote != nullptr && G_IS_INET_SOCKET_ADDRESS(remote))
        {
            g_autofree char* text = g_inet_address_to_string(g_inet_socket_address_get_address(G_INET_SOCKET_ADDRESS(remote)));
            address = text ? text : "";
        }
        if (!self->Enter(address))
        {
            return TRUE;
        }
        std::unique_ptr<Channel> channel(Channel::Accept(connection, *self->m_identity));
        if (channel)
        {
            self->m_handler(*channel, address);
        }
        self->Leave(address);
        return TRUE;
    }
}
