#include "Discovery.h"

#include "ShareClock.h"

#include "PeerTable.h"

#include <iostream>
#include <iterator>

namespace Gibson
{
    namespace
    {
        constexpr double MillisecondsPerSecond = 1000;
    }

    Discovery::~Discovery()
    {
        m_alive.reset();
        if (m_keepalive != 0)
        {
            g_source_remove(m_keepalive);
        }
        if (m_networkSignal != 0)
        {
            g_signal_handler_disconnect(g_network_monitor_get_default(), m_networkSignal);
        }
        if (m_source != nullptr)
        {
            g_source_destroy(m_source);
            g_source_unref(m_source);
        }
        g_clear_object(&m_udp);
    }

    void Discovery::Start(DiscoverySettings settings)
    {
        m_settings = std::move(settings);
        m_ifaces = LocalInterfaces(m_settings.testMode);
        Open();
        AnnounceBurst();
        ScheduleKeepalive();
        m_networkSignal = g_signal_connect_swapped(g_network_monitor_get_default(), "network-changed", G_CALLBACK(+[](Discovery* self, gboolean) {
            self->Reannounce();
        }), this);
    }

    void Discovery::Reannounce()
    {
        m_ifaces = LocalInterfaces(m_settings.testMode);
        AnnounceBurst();
    }

    void Discovery::Open()
    {
        g_autoptr(GError) error = nullptr;
        m_udp = g_socket_new(G_SOCKET_FAMILY_IPV4, G_SOCKET_TYPE_DATAGRAM, G_SOCKET_PROTOCOL_DEFAULT, &error);
        if (m_udp == nullptr)
        {
            std::cerr << "no discovery: " << error->message << std::endl;
            return;
        }
        g_socket_set_broadcast(m_udp, TRUE);
        g_socket_set_blocking(m_udp, FALSE);
        g_autoptr(GInetAddress) any = g_inet_address_new_any(G_SOCKET_FAMILY_IPV4);
        g_autoptr(GSocketAddress) address = g_inet_socket_address_new(any, m_settings.beaconPort);
        if (!g_socket_bind(m_udp, address, TRUE, &error))
        {
            std::cerr << "no discovery: " << error->message << std::endl;
            g_clear_object(&m_udp);
            return;
        }
        m_source = g_socket_create_source(m_udp, G_IO_IN, nullptr);
        g_source_set_callback(m_source, G_SOURCE_FUNC(+[](GSocket*, GIOCondition, gpointer data) -> gboolean {
            static_cast<Discovery*>(data)->OnDatagram();
            return G_SOURCE_CONTINUE;
        }), this, nullptr);
        g_source_attach(m_source, nullptr);
    }

    Beacon Discovery::Own() const
    {
        Beacon beacon;
        beacon.fingerprint = m_settings.fingerprint;
        beacon.port = m_settings.port;
        beacon.name = m_settings.name;
        beacon.user = m_settings.user;
        return beacon;
    }

    void Discovery::SendTo(const Beacon& beacon, uint32_t address)
    {
        if (m_udp == nullptr)
        {
            return;
        }
        g_autoptr(GSocketAddress) to = g_inet_socket_address_new_from_string(FormatIpv4(address).c_str(), m_settings.beaconPort);
        const std::string data = EncodeBeacon(beacon);
        g_socket_send_to(m_udp, to, data.data(), data.size(), nullptr, nullptr);
    }

    void Discovery::Broadcast(bool query, bool goodbye, bool asleep)
    {
        Beacon beacon = Own();
        beacon.query = query;
        beacon.goodbye = goodbye;
        beacon.asleep = asleep;
        for (const Iface& iface : m_ifaces)
        {
            SendTo(beacon, iface.broadcast);
        }
    }

    void Discovery::SayGoodbye(bool asleep)
    {
        m_goodbyeSent = true;
        Broadcast(false, true, asleep);
    }

    void Discovery::AnnounceBurst()
    {
        struct Burst
        {
            Discovery* self;
            std::weak_ptr<int> alive;
            unsigned generation;
        };
        m_goodbyeSent = false;
        // A newer burst replaces the one in progress.
        const unsigned generation = ++m_burstGeneration;
        for (const unsigned delay : AnnounceBurstMs)
        {
            g_timeout_add(delay, [](gpointer data) -> gboolean {
                std::unique_ptr<Burst> burst(static_cast<Burst*>(data));
                if (burst->alive.lock() && burst->generation == burst->self->m_burstGeneration)
                {
                    burst->self->Broadcast(true, false, false);
                }
                return G_SOURCE_REMOVE;
            }, new Burst{this, m_alive, generation});
        }
    }

    void Discovery::ScheduleKeepalive()
    {
        const double base = PresenceTiming{}.keepalive * MillisecondsPerSecond;
        const double jitter = (g_random_double() * 2 - 1) * KeepaliveJitter;
        m_keepalive = g_timeout_add(static_cast<guint>(base * (1 + jitter)), [](gpointer data) -> gboolean {
            auto* self = static_cast<Discovery*>(data);
            self->m_ifaces = LocalInterfaces(self->m_settings.testMode);
            self->Broadcast(false, false, false);
            self->m_keepalive = 0;
            self->ScheduleKeepalive();
            return G_SOURCE_REMOVE;
        }, this);
    }

    void Discovery::OnDatagram()
    {
        char buffer[MaxBeaconBytes + 1];
        while (m_udp != nullptr)
        {
            g_autoptr(GSocketAddress) from = nullptr;
            g_autoptr(GError) error = nullptr;
            const gssize size = g_socket_receive_from(m_udp, &from, buffer, sizeof(buffer), nullptr, &error);
            if (size < 0)
            {
                return;
            }
            if (from == nullptr || !G_IS_INET_SOCKET_ADDRESS(from))
            {
                continue;
            }
            g_autofree char* text = g_inet_address_to_string(g_inet_socket_address_get_address(G_INET_SOCKET_ADDRESS(from)));
            const uint32_t address = ParseIpv4(text);
            const auto beacon = ParseBeacon(std::string_view(buffer, static_cast<size_t>(size)));
            // Our own beacons come back to us, and so may ones from off our network.
            if (beacon && beacon->fingerprint != m_settings.fingerprint && OnLink(address, m_ifaces))
            {
                m_heard(*beacon, address);
            }
        }
    }

    void Discovery::AnswerQuery(const std::string& fingerprint, uint32_t address)
    {
        const double now = Now();
        // Replies older than the gap are of no use; letting them go keeps this small.
        for (auto it = m_lastReply.begin(); it != m_lastReply.end();)
        {
            it = now - it->second >= QueryReplyMinGapSeconds ? m_lastReply.erase(it) : std::next(it);
        }
        double& last = m_lastReply[fingerprint];
        if (now - last < QueryReplyMinGapSeconds)
        {
            return;
        }
        last = now;
        struct Reply
        {
            Discovery* self;
            std::weak_ptr<int> alive;
            uint32_t address;
        };
        g_timeout_add(g_random_int_range(0, static_cast<gint>(QueryReplyJitterMs)), [](gpointer data) -> gboolean {
            std::unique_ptr<Reply> reply(static_cast<Reply*>(data));
            if (reply->alive.lock())
            {
                reply->self->SendReply(reply->address);
            }
            return G_SOURCE_REMOVE;
        }, new Reply{this, m_alive, address});
    }

    void Discovery::SendReply(uint32_t address)
    {
        if (m_settings.testMode)
        {
            // Instances on one machine share an address: say it to all of them.
            Broadcast(false, false, false);
            return;
        }
        SendTo(Own(), address);
    }
}
