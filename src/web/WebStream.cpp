#include "WebStream.h"

#include <poll.h>

#include <algorithm>

namespace Gibson
{
    namespace
    {
        constexpr int TickMs = 100;
        constexpr size_t ChunkBytes = 16384;
        // At most this much is read in one call, so a fast sender cannot hold the loop.
        constexpr size_t MaxDrainBytes = 1 << 20;

        struct Handshake
        {
            bool done{};
            bool ok{};
        };

        void OnHandshake(GObject* source, GAsyncResult* result, gpointer data)
        {
            auto* shake = static_cast<Handshake*>(data);
            shake->ok = g_tls_connection_handshake_finish(G_TLS_CONNECTION(source), result, nullptr);
            shake->done = true;
        }

        gboolean Wake(gpointer)
        {
            return G_SOURCE_REMOVE;
        }
    }

    std::unique_ptr<WebStream> WebStream::Accept(GSocketConnection* connection, GTlsCertificate* certificate, int timeoutMs, int writeTimeoutMs)
    {
        if (connection == nullptr || certificate == nullptr)
        {
            return nullptr;
        }
        GSocket* socket = g_socket_connection_get_socket(connection);
        g_socket_set_blocking(socket, TRUE);
        g_socket_set_timeout(socket, static_cast<guint>(std::max(1, writeTimeoutMs / 1000)));
        g_autoptr(GError) error = nullptr;
        GIOStream* tls = g_tls_server_connection_new(G_IO_STREAM(connection), certificate, &error);
        if (tls == nullptr)
        {
            return nullptr;
        }
        // Browsers often just drop the connection; that is not an attack on anything.
        g_tls_connection_set_require_close_notify(G_TLS_CONNECTION(tls), FALSE);

        // The handshake as a whole has a deadline, so a client sending a byte now
        // and then cannot hold this thread (the socket timeout is per read).
        GMainContext* context = g_main_context_new();
        g_main_context_push_thread_default(context);
        GCancellable* cancel = g_cancellable_new();
        Handshake shake;
        g_tls_connection_handshake_async(G_TLS_CONNECTION(tls), G_PRIORITY_DEFAULT, cancel, OnHandshake, &shake);
        const gint64 deadline = g_get_monotonic_time() + static_cast<gint64>(timeoutMs) * 1000;
        while (!shake.done)
        {
            if (g_get_monotonic_time() >= deadline)
            {
                g_cancellable_cancel(cancel);
            }
            GSource* tick = g_timeout_source_new(TickMs);
            g_source_set_callback(tick, Wake, nullptr, nullptr);
            g_source_attach(tick, context);
            g_main_context_iteration(context, TRUE);
            g_source_destroy(tick);
            g_source_unref(tick);
        }
        g_object_unref(cancel);
        g_main_context_pop_thread_default(context);
        g_main_context_unref(context);
        if (!shake.ok)
        {
            g_object_unref(tls);
            return nullptr;
        }
        return std::unique_ptr<WebStream>(new WebStream(connection, tls));
    }

    WebStream::WebStream(GSocketConnection* connection, GIOStream* tls)
        : m_connection{connection}
        , m_tls{tls}
    {
    }

    WebStream::~WebStream()
    {
        // Leaves the socket to the server, which closes it after the thread returns.
        g_object_unref(m_tls);
    }

    int WebStream::Fd() const
    {
        return g_socket_get_fd(g_socket_connection_get_socket(m_connection));
    }

    bool WebStream::SendAll(std::string_view data)
    {
        if (m_closed)
        {
            return false;
        }
        gsize written = 0;
        g_autoptr(GError) error = nullptr;
        if (!g_output_stream_write_all(g_io_stream_get_output_stream(m_tls), data.data(), data.size(), &written, nullptr, &error) ||
            written != data.size())
        {
            m_closed = true;
            return false;
        }
        return true;
    }

    bool WebStream::Drain(std::string& buffer)
    {
        auto* in = G_POLLABLE_INPUT_STREAM(g_io_stream_get_input_stream(m_tls));
        char chunk[ChunkBytes];
        size_t taken = 0;
        while (!m_closed && taken < MaxDrainBytes)
        {
            g_autoptr(GError) error = nullptr;
            const gssize got = g_pollable_input_stream_read_nonblocking(in, chunk, sizeof chunk, nullptr, &error);
            if (got > 0)
            {
                buffer.append(chunk, static_cast<size_t>(got));
                taken += static_cast<size_t>(got);
                continue;
            }
            if (got < 0 && g_error_matches(error, G_IO_ERROR, G_IO_ERROR_WOULD_BLOCK))
            {
                break;
            }
            m_closed = true;
        }
        return !m_closed;
    }

    bool WebStream::ReceiveSome(std::string& buffer, int timeoutMs)
    {
        const size_t before = buffer.size();
        if (!Drain(buffer) || buffer.size() > before)
        {
            return buffer.size() > before;
        }
        pollfd wait{Fd(), POLLIN, 0};
        if (poll(&wait, 1, timeoutMs) > 0)
        {
            Drain(buffer);
        }
        return buffer.size() > before;
    }
}
