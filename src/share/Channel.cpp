#include "Channel.h"

#ifdef _WIN32
#include <winsock2.h>
#include <mstcpip.h>
#else
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#endif

#include <algorithm>
#include <cstring>

namespace Gibson
{
    namespace
    {
        gboolean AcceptAny(GTlsConnection*, GTlsCertificate*, GTlsCertificateFlags, gpointer)
        {
            return TRUE;
        }

        gboolean AcceptPinned(GTlsConnection*, GTlsCertificate* certificate, GTlsCertificateFlags, gpointer data)
        {
            return Identity::FingerprintOf(certificate) == *static_cast<const std::string*>(data);
        }

        // Peers are known by their pinned fingerprint, never by a certificate
        // authority, so the system's trust store is no use here. Left unset,
        // the first connection loads and keeps every system CA (about 18 MB).
        // It must be null from the start: the backend fetches the default
        // database while it makes the connection, before a setter could run.
        GIOStream* NewServerTls(GIOStream* base, GTlsCertificate* certificate, GError** error)
        {
            GTlsBackend* backend = g_tls_backend_get_default();
            return G_IO_STREAM(g_initable_new(g_tls_backend_get_server_connection_type(backend), nullptr, error, "base-io-stream", base,
                "certificate", certificate, "database", nullptr, nullptr));
        }

        GIOStream* NewClientTls(GIOStream* base, GError** error)
        {
            GTlsBackend* backend = g_tls_backend_get_default();
            return G_IO_STREAM(g_initable_new(g_tls_backend_get_client_connection_type(backend), nullptr, error, "base-io-stream", base,
                "database", nullptr, nullptr));
        }

        std::string PeerFingerprintOf(GTlsConnection* tls)
        {
            // Owned by the connection.
            GTlsCertificate* peer = g_tls_connection_get_peer_certificate(tls);
            return peer ? Identity::FingerprintOf(peer) : std::string{};
        }
    }

    Channel::Channel(GIOStream* tls, GSocketConnection* base, std::string peerFingerprint)
        : m_tls{tls}
        , m_base{base}
        , m_peer{std::move(peerFingerprint)}
    {
    }

    Channel::~Channel()
    {
        g_io_stream_close(m_tls, nullptr, nullptr);
        g_object_unref(m_tls);
        g_object_unref(m_base);
    }

    std::string Channel::PeerAddress() const
    {
        g_autoptr(GSocketAddress) remote = g_socket_connection_get_remote_address(m_base, nullptr);
        if (remote == nullptr || !G_IS_INET_SOCKET_ADDRESS(remote))
        {
            return {};
        }
        g_autofree char* text = g_inet_address_to_string(g_inet_socket_address_get_address(G_INET_SOCKET_ADDRESS(remote)));
        return text ? text : "";
    }

    void Channel::SetTimeout(int seconds)
    {
        g_socket_set_timeout(g_socket_connection_get_socket(m_base), static_cast<guint>(seconds));
    }

    void Channel::SetIdleForever()
    {
        SetTimeout(0);
    }

    void Channel::EnableKeepalive(GSocket* socket)
    {
        g_socket_set_keepalive(socket, TRUE);
        const int fd = g_socket_get_fd(socket);
#ifdef _WIN32
        tcp_keepalive keepalive{};
        keepalive.onoff = 1;
        keepalive.keepalivetime = static_cast<u_long>(KeepIdleSeconds * 1000);
        keepalive.keepaliveinterval = static_cast<u_long>(KeepIntervalSeconds * 1000);
        DWORD returned = 0;
        WSAIoctl(static_cast<SOCKET>(fd), SIO_KEEPALIVE_VALS, &keepalive, sizeof(keepalive), nullptr, 0, &returned, nullptr, nullptr);
#else
        const int idle = KeepIdleSeconds, interval = KeepIntervalSeconds, count = KeepCount;
#ifdef __APPLE__
        setsockopt(fd, IPPROTO_TCP, TCP_KEEPALIVE, &idle, sizeof(idle));
#else
        setsockopt(fd, IPPROTO_TCP, TCP_KEEPIDLE, &idle, sizeof(idle));
#endif
        setsockopt(fd, IPPROTO_TCP, TCP_KEEPINTVL, &interval, sizeof(interval));
        setsockopt(fd, IPPROTO_TCP, TCP_KEEPCNT, &count, sizeof(count));
#endif
    }

    void Channel::Close()
    {
        if (m_closed.exchange(true))
        {
            return;
        }
        // Shutting the socket wakes a read blocked in another thread.
#ifdef _WIN32
        shutdown(g_socket_get_fd(g_socket_connection_get_socket(m_base)), SD_BOTH);
#else
        shutdown(g_socket_get_fd(g_socket_connection_get_socket(m_base)), SHUT_RDWR);
#endif
    }

    bool Channel::ReadExactly(char* buffer, size_t length)
    {
        if (m_closed)
        {
            return false;
        }
        GInputStream* in = g_io_stream_get_input_stream(m_tls);
        const int64_t deadline = m_readDeadline;
        if (deadline == 0)
        {
            gsize got = 0;
            const gboolean ok = g_input_stream_read_all(in, buffer, length, &got, nullptr, nullptr);
            return ok && got == length;
        }
        // Piece by piece, checking the clock between pieces (each read still ends
        // at the socket's own timeout when nothing comes at all).
        size_t got = 0;
        while (got < length)
        {
            if (g_get_monotonic_time() > deadline)
            {
                return false;
            }
            const gssize piece = g_input_stream_read(in, buffer + got, length - got, nullptr, nullptr);
            if (piece <= 0)
            {
                return false;
            }
            got += static_cast<size_t>(piece);
        }
        return true;
    }

    bool Channel::WriteAll(const char* data, size_t length)
    {
        std::lock_guard lock(m_write);
        if (m_closed)
        {
            return false;
        }
        gsize put = 0;
        GOutputStream* out = g_io_stream_get_output_stream(m_tls);
        const gboolean ok = g_output_stream_write_all(out, data, length, &put, nullptr, nullptr);
        return ok && put == length && g_output_stream_flush(out, nullptr, nullptr);
    }

    bool Channel::ReadFrame(Fields& fields)
    {
        unsigned char header[4];
        if (!ReadExactly(reinterpret_cast<char*>(header), sizeof(header)))
        {
            return false;
        }
        const std::optional<size_t> length = FrameLength(header);
        if (!length)
        {
            return false;
        }
        std::string payload(*length, '\0');
        if (*length > 0 && !ReadExactly(payload.data(), *length))
        {
            return false;
        }
        if (static_cast<size_t>(std::count(payload.begin(), payload.end(), '\n')) >= MaxFrameFields)
        {
            return false;
        }
        fields = ParseFields(payload);
        return true;
    }

    bool Channel::WriteFrame(const Fields& fields)
    {
        const std::string frame = EncodeFrame(fields);
        return WriteAll(frame.data(), frame.size());
    }

    Channel* Channel::Accept(GSocketConnection* connection, const Identity& identity)
    {
        GSocket* socket = g_socket_connection_get_socket(connection);
        g_socket_set_timeout(socket, HandshakeTimeoutSeconds);
        EnableKeepalive(socket);
        g_autoptr(GError) error = nullptr;
        GIOStream* tls = NewServerTls(G_IO_STREAM(connection), identity.Certificate(), &error);
        if (tls == nullptr)
        {
            return nullptr;
        }
        g_object_set(tls, "authentication-mode", G_TLS_AUTHENTICATION_REQUIRED, nullptr);
        g_signal_connect(tls, "accept-certificate", G_CALLBACK(AcceptAny), nullptr);
        if (!g_tls_connection_handshake(G_TLS_CONNECTION(tls), nullptr, &error))
        {
            g_object_unref(tls);
            return nullptr;
        }
        const std::string peer = PeerFingerprintOf(G_TLS_CONNECTION(tls));
        if (!ValidFingerprint(peer))
        {
            g_object_unref(tls);
            return nullptr;
        }
        g_socket_set_timeout(socket, IdleTimeoutSeconds);
        return new Channel(tls, G_SOCKET_CONNECTION(g_object_ref(connection)), peer);
    }

    Channel* Channel::Connect(const std::string& address, uint16_t port, const Identity& identity, const std::string& expected,
        std::string& error)
    {
        return Dial(address, port, identity, expected, true, error);
    }

    Channel* Channel::ConnectUnpinned(const std::string& address, uint16_t port, const Identity& identity, std::string& error)
    {
        return Dial(address, port, identity, {}, false, error);
    }

    Channel* Channel::Dial(const std::string& address, uint16_t port, const Identity& identity, const std::string& expected, bool pinned,
        std::string& error)
    {
        g_autoptr(GSocketClient) client = g_socket_client_new();
        g_socket_client_set_family(client, G_SOCKET_FAMILY_IPV4);
        g_socket_client_set_timeout(client, HandshakeTimeoutSeconds);
        g_autoptr(GError) failure = nullptr;
        g_autoptr(GSocketConnectable) target = g_network_address_new(address.c_str(), port);
        GSocketConnection* connection = g_socket_client_connect(client, target, nullptr, &failure);
        if (connection == nullptr)
        {
            error = failure ? failure->message : "cannot connect";
            return nullptr;
        }
        GSocket* socket = g_socket_connection_get_socket(connection);
        g_socket_set_timeout(socket, HandshakeTimeoutSeconds);
        EnableKeepalive(socket);
        GIOStream* tls = NewClientTls(G_IO_STREAM(connection), &failure);
        if (tls == nullptr)
        {
            error = failure ? failure->message : "no tls";
            g_object_unref(connection);
            return nullptr;
        }
        std::string want = expected;
        g_tls_connection_set_certificate(G_TLS_CONNECTION(tls), identity.Certificate());
        if (pinned)
        {
            g_signal_connect(tls, "accept-certificate", G_CALLBACK(AcceptPinned), &want);
        }
        else
        {
            g_signal_connect(tls, "accept-certificate", G_CALLBACK(AcceptAny), nullptr);
        }
        if (!g_tls_connection_handshake(G_TLS_CONNECTION(tls), nullptr, &failure))
        {
            error = failure ? failure->message : "handshake failed";
            g_object_unref(tls);
            g_object_unref(connection);
            return nullptr;
        }
        if (pinned)
        {
            // The signal's data is gone after this call; the check is done.
            g_signal_handlers_disconnect_by_func(tls, reinterpret_cast<gpointer>(AcceptPinned), &want);
        }
        const std::string peer = PeerFingerprintOf(G_TLS_CONNECTION(tls));
        if (pinned ? peer != expected : !ValidFingerprint(peer))
        {
            error = "unexpected certificate";
            g_object_unref(tls);
            g_object_unref(connection);
            return nullptr;
        }
        g_socket_set_timeout(socket, IdleTimeoutSeconds);
        return new Channel(tls, connection, peer);
    }
}
