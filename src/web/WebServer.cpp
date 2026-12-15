#include "WebServer.h"

#include "Http.h"
#include "Pty.h"
#include "Tmux.h"
#include "WebAssets.h"
#include "WebSocket.h"
#include "WebStream.h"

#include <gio/gunixsocketaddress.h>
#include <poll.h>
#include <sys/socket.h>

#include <algorithm>
#include <chrono>
#include <iostream>

namespace Gibson
{
    namespace
    {
        constexpr int ThreadsMax = MaxWebConnections;
        constexpr int HeaderTimeoutMs = 10000;
        constexpr int WriteTimeoutMs = 10000;
        constexpr int PollMs = 100;
        constexpr int StopWaitMs = 2000;
        constexpr size_t MaxBodyBytes = 256;
        constexpr int MinCols = 10;
        constexpr int MaxCols = 500;
        constexpr int MinRows = 3;
        constexpr int MaxRows = 200;
        // __Host-: the browser keeps it to this exact origin, over https only.
        constexpr const char* CookieName = "__Host-gibson_web";
        // Long enough that a phone can close the browser and come back without a new PIN
        // while Gibson is still serving. Restarting Gibson makes a new PIN and drops tokens.
        constexpr int CookieMaxAgeSeconds = 30 * 24 * 60 * 60;

        int64_t NowSeconds()
        {
            return g_get_monotonic_time() / G_USEC_PER_SEC;
        }

        // Plain socket I/O, only for answering an http:// request with the https:// address.
        bool SendAll(int fd, std::string_view data)
        {
            size_t done = 0;
            while (done < data.size())
            {
                const ssize_t put = send(fd, data.data() + done, data.size() - done, MSG_NOSIGNAL | MSG_DONTWAIT);
                if (put > 0)
                {
                    done += static_cast<size_t>(put);
                    continue;
                }
                if (put < 0 && errno != EAGAIN && errno != EINTR)
                {
                    return false;
                }
                pollfd wait{fd, POLLOUT, 0};
                if (poll(&wait, 1, WriteTimeoutMs) <= 0)
                {
                    return false;
                }
            }
            return true;
        }

        // Appends what arrives to `buffer` within `timeoutMs`; false once the client
        // has closed or the socket broke (a FIN sets no POLLHUP, so it is told here).
        bool ReceiveSome(int fd, std::string& buffer, int timeoutMs)
        {
            pollfd wait{fd, POLLIN, 0};
            if (poll(&wait, 1, timeoutMs) <= 0)
            {
                return true;
            }
            char chunk[4096];
            const ssize_t got = recv(fd, chunk, sizeof chunk, MSG_DONTWAIT);
            if (got <= 0)
            {
                return got < 0 && (errno == EAGAIN || errno == EINTR);
            }
            buffer.append(chunk, static_cast<size_t>(got));
            return true;
        }

        std::string JsonString(const std::string& text)
        {
            std::string out = "\"";
            for (const char c : text)
            {
                if (c == '"' || c == '\\')
                {
                    out.push_back('\\');
                }
                if (static_cast<unsigned char>(c) >= 0x20)
                {
                    out.push_back(c);
                }
            }
            return out + "\"";
        }

        // A page from another site must not drive the terminal with the user's cookie.
        // The page is only ever served over https, so that is its origin's scheme.
        bool SameOrigin(const HttpRequest& request)
        {
            const auto origin = request.headers.find("origin");
            if (origin == request.headers.end())
            {
                return true; // not a browser page: scripts and curl send none
            }
            const auto host = request.headers.find("host");
            return host != request.headers.end() && !host->second.empty() && origin->second == "https://" + host->second;
        }

        // A Host header fit to put back in a Location: a name or address and a port.
        bool PlainHost(const std::string& host)
        {
            return !host.empty() && host.size() <= 255 &&
                host.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-:[]") == std::string::npos;
        }

        // Someone typed http://: point them at the same page over https. Nothing else
        // is ever answered without TLS.
        void RedirectToHttps(int fd)
        {
            std::string data;
            size_t headEnd = std::string::npos;
            const auto deadline = g_get_monotonic_time() + HeaderTimeoutMs * 1000;
            while ((headEnd = HeaderEnd(data)) == std::string::npos)
            {
                if (data.size() > MaxHeaderBytes || g_get_monotonic_time() > deadline)
                {
                    return;
                }
                if (!ReceiveSome(fd, data, PollMs))
                {
                    return;
                }
            }
            const auto request = ParseHttpRequest(std::string_view(data).substr(0, headEnd));
            const auto host = request ? request->headers.find("host") : std::map<std::string, std::string>::const_iterator{};
            if (!request || host == request->headers.end() || !PlainHost(host->second))
            {
                SendAll(fd, HttpResponse(400, "text/plain", "this page is served over https"));
                return;
            }
            // Only the root: a path from an unencrypted request is not worth keeping.
            SendAll(fd, HttpResponse(301, "text/plain", "this page is served over https", {{"Location", "https://" + host->second + "/"}}));
        }

        // Waits for the first byte without taking it: a TLS handshake or plain http.
        int PeekFirstByte(int fd)
        {
            const auto deadline = g_get_monotonic_time() + HeaderTimeoutMs * 1000;
            while (g_get_monotonic_time() < deadline)
            {
                pollfd wait{fd, POLLIN, 0};
                if (poll(&wait, 1, PollMs) <= 0)
                {
                    continue;
                }
                unsigned char byte = 0;
                const ssize_t got = recv(fd, &byte, 1, MSG_PEEK | MSG_DONTWAIT);
                if (got == 1)
                {
                    return byte;
                }
                if (got == 0 || (errno != EAGAIN && errno != EINTR))
                {
                    return -1;
                }
            }
            return -1;
        }

        bool IsLoggedIn(const WebAuth& auth, const HttpRequest& request)
        {
            const auto cookie = request.headers.find("cookie");
            return cookie != request.headers.end() && auth.Valid(CookieValue(cookie->second, CookieName));
        }

        std::string ListSessionsJson()
        {
            const auto args = ListSessionsArgv();
            std::vector<char*> argv;
            for (const std::string& arg : args)
            {
                argv.push_back(const_cast<char*>(arg.c_str()));
            }
            argv.push_back(nullptr);
            g_autofree gchar* output = nullptr;
            gint status = 0;
            std::string sessions;
            if (g_spawn_sync(nullptr, argv.data(), nullptr, static_cast<GSpawnFlags>(G_SPAWN_SEARCH_PATH | G_SPAWN_STDERR_TO_DEV_NULL), nullptr,
                    nullptr, &output, nullptr, &status, nullptr) &&
                output)
            {
                for (const TmuxSession& session : ParseSessions(output))
                {
                    sessions += std::string(sessions.empty() ? "" : ",") + "{\"name\":" + JsonString(session.name) + ",\"command\":" +
                        JsonString(session.command) + ",\"path\":" + JsonString(session.path) + ",\"created\":" +
                        std::to_string(session.created) + ",\"attached\":" + std::to_string(session.attached) + "}";
                }
            }
            return "{\"sessions\":[" + sessions + "]}";
        }

        bool RunQuietly(const std::vector<std::string>& args)
        {
            std::vector<char*> argv;
            for (const std::string& arg : args)
            {
                argv.push_back(const_cast<char*>(arg.c_str()));
            }
            argv.push_back(nullptr);
            gint status = 0;
            return g_spawn_sync(nullptr, argv.data(), nullptr,
                       static_cast<GSpawnFlags>(G_SPAWN_SEARCH_PATH | G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL), nullptr, nullptr,
                       nullptr, nullptr, &status, nullptr) &&
                g_spawn_check_wait_status(status, nullptr);
        }

        // A new tmux session running the user's shell in their home folder; its name, or empty.
        std::string StartShell()
        {
            const char* shell = g_getenv("SHELL");
            const std::string name = NewShellSessionName(g_get_real_time());
            return RunQuietly(NewShellArgv(name, shell && *shell ? shell : "/bin/sh", g_get_home_dir())) ? name : "";
        }

        int ClampedNumber(const std::string& text, int low, int high, int fallback)
        {
            if (text.empty())
            {
                return fallback;
            }
            const gint64 value = g_ascii_strtoll(text.c_str(), nullptr, 10);
            return static_cast<int>(std::clamp<gint64>(value, low, high));
        }

        void RunWebSocket(WebStream& stream, const std::string& session, int cols, int rows, const std::atomic<bool>& stopping)
        {
            RunQuietly(WindowSizeArgv());

            Pty pty;
            if (!pty.Start(AttachArgv(session), cols, rows))
            {
                stream.SendAll(EncodeWsFrame(WsOpcode::Close, std::string("\x03\xf3", 2)));
                return;
            }
            WsReader reader;
            char buffer[8192];
            bool open = true;
            while (open && !stopping)
            {
                pollfd waits[2] = {{stream.Fd(), POLLIN, 0}, {pty.Master(), POLLIN, 0}};
                poll(waits, 2, PollMs);
                if (waits[1].revents & (POLLIN | POLLHUP | POLLERR))
                {
                    const long got = pty.Read(buffer, sizeof buffer);
                    if (got > 0)
                    {
                        open = stream.SendAll(EncodeWsFrame(WsOpcode::Binary, std::string_view(buffer, static_cast<size_t>(got))));
                    }
                    else if (got < 0)
                    {
                        // The tmux client ended: the command did, or the session was killed.
                        stream.SendAll(EncodeWsFrame(WsOpcode::Close, std::string("\x03\xe8", 2)));
                        break;
                    }
                }
                if (waits[0].revents & (POLLIN | POLLHUP | POLLERR))
                {
                    // A part of a TLS record may come alone: only a close ends it.
                    std::string bytes;
                    stream.ReceiveSome(bytes, 0);
                    if (stream.Closed())
                    {
                        break;
                    }
                    reader.Feed(bytes);
                }
                while (open)
                {
                    const auto frame = reader.Next();
                    if (!frame)
                    {
                        open = !reader.Failed();
                        break;
                    }
                    switch (frame->opcode)
                    {
                    case WsOpcode::Binary:
                        open = pty.Write(frame->payload);
                        break;
                    case WsOpcode::Text:
                        // "r<cols>,<rows>" resizes.
                        if (frame->payload.size() > 1 && frame->payload[0] == 'r')
                        {
                            const size_t comma = frame->payload.find(',');
                            if (comma != std::string::npos)
                            {
                                pty.Resize(ClampedNumber(frame->payload.substr(1, comma - 1), MinCols, MaxCols, cols),
                                    ClampedNumber(frame->payload.substr(comma + 1), MinRows, MaxRows, rows));
                            }
                        }
                        break;
                    case WsOpcode::Ping:
                        open = stream.SendAll(EncodeWsFrame(WsOpcode::Pong, frame->payload));
                        break;
                    case WsOpcode::Close:
                        stream.SendAll(EncodeWsFrame(WsOpcode::Close, ""));
                        open = false;
                        break;
                    default:
                        break;
                    }
                }
                if (pty.Reap())
                {
                    break;
                }
            }
            // Only the tmux client is stopped; the session and its command go on.
            pty.Stop();
        }
    }

    WebServer::~WebServer()
    {
        Stop();
        g_clear_object(&m_certificate);
    }

    void WebServer::SetCertificate(GTlsCertificate* certificate)
    {
        if (certificate)
        {
            g_object_ref(certificate);
        }
        g_clear_object(&m_certificate);
        m_certificate = certificate;
    }

    uint16_t WebServer::Start(uint16_t preferred)
    {
        if (m_service)
        {
            return m_port;
        }
        if (!m_certificate)
        {
            std::cerr << "web terminals: no certificate, so not served" << std::endl;
            return 0;
        }
        m_stopping = false;
        GSocketService* service = g_threaded_socket_service_new(ThreadsMax);
        g_autoptr(GError) error = nullptr;
        uint16_t port = 0;
        if (preferred != 0 && g_socket_listener_add_inet_port(G_SOCKET_LISTENER(service), preferred, nullptr, &error))
        {
            port = preferred;
        }
        else
        {
            g_clear_error(&error);
            port = g_socket_listener_add_any_inet_port(G_SOCKET_LISTENER(service), nullptr, &error);
        }
        if (port == 0)
        {
            std::cerr << "web terminals: cannot listen: " << (error ? error->message : "?") << std::endl;
            g_object_unref(service);
            return 0;
        }
        g_signal_connect(service, "run", G_CALLBACK(&WebServer::OnRun), this);
        g_socket_service_start(service);
        m_service = service;
        m_port = port;
        return port;
    }

    void WebServer::SetPeersJson(std::string json)
    {
        std::lock_guard lock{m_peersMutex};
        m_peersJson = json.empty() ? "{\"peers\":[]}" : std::move(json);
    }

    void WebServer::SetFileBrowse(WebFileListFn list, WebFileFetchFn fetch)
    {
        std::lock_guard lock{m_filesMutex};
        m_listFiles = std::move(list);
        m_fetchFile = std::move(fetch);
    }

    void WebServer::Stop()
    {
        if (!m_service)
        {
            return;
        }
        m_stopping = true;
        g_socket_service_stop(m_service);
        g_socket_listener_close(G_SOCKET_LISTENER(m_service));
        {
            std::unique_lock lock{m_mutex};
            m_idle.wait_for(lock, std::chrono::milliseconds(StopWaitMs), [this] { return m_total == 0; });
        }
        g_signal_handlers_disconnect_by_data(m_service, this);
        g_object_unref(m_service);
        m_service = nullptr;
        m_port = 0;
    }

    bool WebServer::Enter(const std::string& address)
    {
        std::lock_guard lock{m_mutex};
        if (m_total >= MaxWebConnections || m_perAddress[address] >= MaxWebConnectionsPerAddress)
        {
            return false;
        }
        ++m_total;
        ++m_perAddress[address];
        return true;
    }

    void WebServer::Leave(const std::string& address)
    {
        std::lock_guard lock{m_mutex};
        --m_total;
        if (--m_perAddress[address] == 0)
        {
            m_perAddress.erase(address);
        }
        m_idle.notify_all();
    }

    bool OnLocalNetwork(const std::string& address)
    {
        g_autoptr(GInetAddress) parsed = g_inet_address_new_from_string(address.c_str());
        if (parsed == nullptr)
        {
            return false;
        }
        const guint8* bytes = g_inet_address_to_bytes(parsed);
        const gsize size = g_inet_address_get_native_size(parsed);
        // ::ffff:a.b.c.d is the IPv4 address a.b.c.d.
        constexpr guint8 MappedPrefix[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff};
        const bool mapped = size == 16 && std::equal(MappedPrefix, MappedPrefix + 12, bytes);
        if (size == 4 || mapped)
        {
            const guint8* v4 = mapped ? bytes + 12 : bytes;
            return v4[0] == 127 || v4[0] == 10 || (v4[0] == 172 && (v4[1] & 0xf0) == 16) || (v4[0] == 192 && v4[1] == 168) ||
                   (v4[0] == 169 && v4[1] == 254) || (v4[0] == 100 && (v4[1] & 0xc0) == 64);
        }
        return g_inet_address_get_is_loopback(parsed) || g_inet_address_get_is_link_local(parsed) || (bytes[0] & 0xfe) == 0xfc;
    }

    gboolean WebServer::OnRun(GThreadedSocketService*, GSocketConnection* connection, GObject*, gpointer data)
    {
        auto* self = static_cast<WebServer*>(data);
        std::string address = "?";
        g_autoptr(GSocketAddress) remote = g_socket_connection_get_remote_address(connection, nullptr);
        if (G_IS_INET_SOCKET_ADDRESS(remote))
        {
            g_autofree gchar* text = g_inet_address_to_string(g_inet_socket_address_get_address(G_INET_SOCKET_ADDRESS(remote)));
            address = text;
        }
        // Not logged: anything scanning the internet would fill the journal.
        if (!OnLocalNetwork(address))
        {
            return TRUE;
        }
        if (self->Enter(address))
        {
            self->Serve(connection, address);
            self->Leave(address);
        }
        return TRUE;
    }

    void WebServer::Serve(GSocketConnection* connection, const std::string& address)
    {
        const int fd = g_socket_get_fd(g_socket_connection_get_socket(connection));
        const int first = PeekFirstByte(fd);
        if (first < 0)
        {
            return;
        }
        if (first != TlsHandshakeByte)
        {
            RedirectToHttps(fd);
            return;
        }
        const auto stream = WebStream::Accept(connection, m_certificate, HeaderTimeoutMs, WriteTimeoutMs);
        if (!stream)
        {
            return;
        }
        std::string data;
        size_t headEnd = std::string::npos;
        const auto deadline = g_get_monotonic_time() + HeaderTimeoutMs * 1000;
        while ((headEnd = HeaderEnd(data)) == std::string::npos)
        {
            if (data.size() > MaxHeaderBytes || g_get_monotonic_time() > deadline || stream->Closed() || m_stopping)
            {
                return;
            }
            stream->ReceiveSome(data, PollMs);
        }
        const auto request = ParseHttpRequest(std::string_view(data).substr(0, headEnd));
        if (!request || !SameOrigin(*request))
        {
            stream->SendAll(HttpResponse(400, "text/plain", "bad request"));
            return;
        }
        auto reply = [&](int status, std::string_view type, std::string_view body, const std::map<std::string, std::string>& extra = {}) {
            stream->SendAll(HttpResponse(status, type, body, extra));
        };

        if (request->method == "POST" && request->path == "/api/login")
        {
            const auto length = request->headers.find("content-length");
            const size_t size = length == request->headers.end() ? 0 : static_cast<size_t>(g_ascii_strtoull(length->second.c_str(), nullptr, 10));
            if (size == 0 || size > MaxBodyBytes)
            {
                reply(400, "text/plain", "bad request");
                return;
            }
            std::string body = data.substr(headEnd);
            for (const auto until = g_get_monotonic_time() + HeaderTimeoutMs * 1000;
                 body.size() < size && g_get_monotonic_time() < until && !stream->Closed();)
            {
                stream->ReceiveSome(body, PollMs);
            }
            if (body.size() < size)
            {
                reply(400, "text/plain", "bad request");
                return;
            }
            std::string pin;
            g_autofree gchar* escaped = g_strndup(body.c_str(), size);
            if (g_str_has_prefix(escaped, "pin="))
            {
                g_autofree gchar* decoded = g_uri_unescape_string(escaped + 4, nullptr);
                pin = decoded ? decoded : "";
            }
            std::string token;
            switch (m_auth.Login(address, pin, NowSeconds(), token))
            {
            case LoginResult::Ok:
                reply(200, "application/json", "{}",
                    {{"Set-Cookie", std::string(CookieName) + "=" + token + "; Path=/; Secure; HttpOnly; SameSite=Strict; Max-Age=" +
                        std::to_string(CookieMaxAgeSeconds)}});
                break;
            case LoginResult::Locked:
                std::cerr << "web terminals: too many wrong PINs from " << address << std::endl;
                reply(429, "application/json", "{}");
                break;
            default:
                std::cerr << "web terminals: wrong PIN from " << address << std::endl;
                reply(401, "application/json", "{}");
                break;
            }
            return;
        }
        if (request->method == "POST" && request->path == "/api/new-session")
        {
            if (!IsLoggedIn(m_auth, *request))
            {
                reply(401, "application/json", "{}");
                return;
            }
            // Starting a shell is as much as typing into one: only the page itself may ask.
            if (!request->headers.count("origin"))
            {
                reply(403, "application/json", "{}");
                return;
            }
            const std::string name = StartShell();
            if (name.empty())
            {
                std::cerr << "web terminals: cannot start a shell for " << address << std::endl;
                reply(500, "application/json", "{}");
                return;
            }
            std::cout << "web terminals: " << address << " started " << name << std::endl;
            reply(200, "application/json", "{\"name\":" + JsonString(name) + "}");
            return;
        }
        if (request->method != "GET")
        {
            reply(400, "text/plain", "bad request");
            return;
        }
        if (request->path == "/api/sessions")
        {
            if (!IsLoggedIn(m_auth, *request))
            {
                reply(401, "application/json", "{}");
                return;
            }
            reply(200, "application/json", ListSessionsJson());
            return;
        }
        if (request->path == "/api/peers")
        {
            if (!IsLoggedIn(m_auth, *request))
            {
                reply(401, "application/json", "{}");
                return;
            }
            std::string body;
            {
                std::lock_guard lock{m_peersMutex};
                body = m_peersJson;
            }
            reply(200, "application/json", body);
            return;
        }
        if (request->path == "/api/files" || request->path == "/api/file")
        {
            if (!IsLoggedIn(m_auth, *request))
            {
                reply(401, "application/json", "{}");
                return;
            }
            WebFileListFn list;
            WebFileFetchFn fetch;
            {
                std::lock_guard lock{m_filesMutex};
                list = m_listFiles;
                fetch = m_fetchFile;
            }
            if (!list || !fetch)
            {
                reply(404, "text/plain", "not found");
                return;
            }
            const std::string peer = request->query.count("peer") ? request->query.at("peer") : "";
            const std::string path = request->query.count("path") ? request->query.at("path") : "/";
            // Fingerprints are 64 lowercase hex; nothing else is dialled.
            if (peer.size() != 64 || peer.find_first_not_of("0123456789abcdef") != std::string::npos)
            {
                reply(404, "text/plain", "not found");
                return;
            }
            if (request->path == "/api/files")
            {
                std::string json;
                std::string error;
                if (!list(peer, path, json, error))
                {
                    reply(error == "not found" ? 404 : 502, "text/plain", error.empty() ? "cannot list" : error);
                    return;
                }
                reply(200, "application/json", json);
                return;
            }
            std::string bytes;
            std::string filename;
            std::string error;
            if (!fetch(peer, path, bytes, filename, error))
            {
                reply(error == "not found" ? 404 : 502, "text/plain", error.empty() ? "cannot read" : error);
                return;
            }
            std::string safeName;
            for (const char c : filename)
            {
                if (c == '"' || c == '\\' || c == '\r' || c == '\n')
                {
                    continue;
                }
                safeName.push_back(c);
            }
            if (safeName.empty())
            {
                safeName = "file";
            }
            reply(200, "application/octet-stream", bytes, {{"Content-Disposition", "attachment; filename=\"" + safeName + "\""}});
            return;
        }
        if (request->path == "/api/windows" || request->path == "/api/window")
        {
            if (!IsLoggedIn(m_auth, *request))
            {
                reply(401, "application/json", "{}");
                return;
            }
            if (!m_feed)
            {
                reply(404, "text/plain", "not found");
                return;
            }
            if (request->path == "/api/windows")
            {
                std::string items;
                for (const WebWindowInfo& window : m_feed->Windows())
                {
                    items += std::string(items.empty() ? "" : ",") + "{\"id\":\"" + std::to_string(window.id) + "\",\"title\":" +
                        JsonString(window.title) + ",\"app\":" + JsonString(window.app) + "}";
                }
                reply(200, "application/json", "{\"windows\":[" + items + "]}");
                return;
            }
            const std::string idText = request->query.count("id") ? request->query.at("id") : "";
            const std::string sinceText = request->query.count("since") ? request->query.at("since") : "0";
            if (idText.empty() || idText.size() > 20 || idText.find_first_not_of("0123456789") != std::string::npos)
            {
                reply(400, "text/plain", "bad request");
                return;
            }
            const auto frame = m_feed->Frame(g_ascii_strtoull(idText.c_str(), nullptr, 10));
            if (!frame)
            {
                reply(204, "text/plain", "");
            }
            else if (std::to_string(frame->seq) == sinceText)
            {
                reply(304, "text/plain", "", {{"X-Seq", std::to_string(frame->seq)}});
            }
            else
            {
                reply(200, "image/jpeg", frame->jpeg, {{"X-Seq", std::to_string(frame->seq)}});
            }
            return;
        }
        if (request->path == "/ws")
        {
            const auto key = request->headers.find("sec-websocket-key");
            const auto upgrade = request->headers.find("upgrade");
            if (!IsLoggedIn(m_auth, *request))
            {
                reply(401, "text/plain", "log in first");
                return;
            }
            const std::string session = request->query.count("session") ? request->query.at("session") : "";
            if (key == request->headers.end() || upgrade == request->headers.end() || !IsGibsonSession(session))
            {
                reply(400, "text/plain", "bad request");
                return;
            }
            // Without an Origin it is not a browser page; the cookie alone is not enough then.
            if (!request->headers.count("origin"))
            {
                reply(403, "text/plain", "forbidden");
                return;
            }
            const int cols = ClampedNumber(request->query.count("cols") ? request->query.at("cols") : "", MinCols, MaxCols, 80);
            const int rows = ClampedNumber(request->query.count("rows") ? request->query.at("rows") : "", MinRows, MaxRows, 24);
            stream->SendAll("HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: " +
                WebSocketAccept(key->second) + "\r\n\r\n");
            std::cout << "web terminals: " << address << " attached to " << session << std::endl;
            RunWebSocket(*stream, session, cols, rows, m_stopping);
            return;
        }
        if (const WebAsset* asset = FindWebAsset(request->path))
        {
            reply(200, asset->mime, std::string_view(asset->data, asset->size));
            return;
        }
        reply(404, "text/plain", "not found");
    }
}
