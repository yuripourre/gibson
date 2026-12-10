#include "LlmApiServer.h"

#include "Http.h"
#include "LlmModels.h"
#include "LlmRequest.h"
#include "LlmRouter.h"

#include <gio/gio.h>

#include <algorithm>
#include <chrono>
#include <iostream>
#include <set>
#include <thread>

namespace Gibson
{
    namespace
    {
        constexpr int ReadSeconds = 10;
        constexpr int WriteSeconds = 60;
        constexpr int WatchMs = 200;
        constexpr const char* NodeHeader = "x-gibson-node";
        constexpr const char* Json = "application/json";

        bool ReceiveSome(GSocket* socket, GCancellable* cancel, std::string& into)
        {
            char buffer[16384];
            g_autoptr(GError) error = nullptr;
            const gssize got = g_socket_receive(socket, buffer, sizeof(buffer), cancel, &error);
            if (got <= 0)
            {
                return false;
            }
            into.append(buffer, static_cast<size_t>(got));
            return true;
        }

        // Whether the client hung up (or sent something it should not have, which is treated alike).
        bool ClientGone(GSocket* socket, GCancellable* cancel)
        {
            const GIOCondition wanted = static_cast<GIOCondition>(G_IO_IN | G_IO_HUP | G_IO_ERR);
            if (!g_socket_condition_timed_wait(socket, wanted, WatchMs * 1000, cancel, nullptr))
            {
                return false;
            }
            const GIOCondition condition = g_socket_condition_check(socket, wanted);
            if (condition == 0)
            {
                return false;
            }
            if ((condition & (G_IO_HUP | G_IO_ERR)) != 0)
            {
                return true;
            }
            char byte;
            g_autoptr(GError) error = nullptr;
            const gssize got = g_socket_receive_with_blocking(socket, &byte, 1, FALSE, cancel, &error);
            // Nothing more is expected from the client: EOF ends the call, extra bytes are ignored.
            return got == 0 || (got < 0 && !g_error_matches(error, G_IO_ERROR, G_IO_ERROR_WOULD_BLOCK));
        }
    }

    LlmApiServer::LlmApiServer(LlmApiSources sources, uint16_t port)
        : m_sources{std::move(sources)}
        , m_port{port}
    {
    }

    LlmApiServer::~LlmApiServer()
    {
        Stop();
    }

    bool LlmApiServer::Start()
    {
        g_autoptr(GError) error = nullptr;
        GSocket* socket = g_socket_new(G_SOCKET_FAMILY_IPV4, G_SOCKET_TYPE_STREAM, G_SOCKET_PROTOCOL_DEFAULT, &error);
        if (socket == nullptr)
        {
            std::cerr << "llm: cannot open a socket" << std::endl;
            return false;
        }
        g_autoptr(GInetAddress) loopback = g_inet_address_new_loopback(G_SOCKET_FAMILY_IPV4);
        g_autoptr(GSocketAddress) where = g_inet_socket_address_new(loopback, m_port);
        if (!g_socket_bind(socket, where, TRUE, &error) || !g_socket_listen(socket, &error))
        {
            std::cerr << "llm: cannot listen on 127.0.0.1:" << m_port << " (" << (error ? error->message : "") << ")" << std::endl;
            g_object_unref(socket);
            return false;
        }
        g_autoptr(GSocketAddress) bound = g_socket_get_local_address(socket, nullptr);
        if (bound != nullptr && G_IS_INET_SOCKET_ADDRESS(bound))
        {
            m_port = g_inet_socket_address_get_port(G_INET_SOCKET_ADDRESS(bound));
        }
        m_listener = socket;
        m_cancel = g_cancellable_new();
        m_stopping = false;
        m_acceptor = std::thread([this] { AcceptLoop(); });
        return true;
    }

    void LlmApiServer::Stop()
    {
        if (m_listener == nullptr)
        {
            return;
        }
        m_stopping = true;
        g_cancellable_cancel(m_cancel);
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            for (Active* active : m_active)
            {
                active->call->Cancel();
                g_socket_shutdown(active->client, TRUE, TRUE, nullptr);
            }
        }
        m_changed.notify_all();
        if (m_acceptor.joinable())
        {
            m_acceptor.join();
        }
        {
            std::unique_lock<std::mutex> lock(m_mutex);
            m_changed.wait(lock, [this] { return m_connections == 0; });
        }
        g_socket_close(m_listener, nullptr);
        g_object_unref(m_listener);
        m_listener = nullptr;
        g_object_unref(m_cancel);
        m_cancel = nullptr;
    }

    void LlmApiServer::AcceptLoop()
    {
        while (!m_stopping)
        {
            g_autoptr(GError) error = nullptr;
            GSocket* client = g_socket_accept(m_listener, m_cancel, &error);
            if (client == nullptr)
            {
                if (m_stopping)
                {
                    break;
                }
                continue;
            }
            bool taken = false;
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                if (m_connections < LlmMaxConnections)
                {
                    ++m_connections;
                    taken = true;
                }
            }
            if (!taken)
            {
                g_socket_set_timeout(client, 2);
                Send(client, LlmErrorResponse(503, "Too many requests at once.", "server_error", "busy", {{"Retry-After", "5"}}));
                g_object_unref(client);
                continue;
            }
            std::thread([this, client] {
                Serve(client);
                g_socket_close(client, nullptr);
                g_object_unref(client);
                {
                    std::lock_guard<std::mutex> lock(m_mutex);
                    --m_connections;
                }
                m_changed.notify_all();
            }).detach();
        }
    }

    void LlmApiServer::Send(GSocket* client, const std::string& data)
    {
        size_t sent = 0;
        while (sent < data.size() && !m_stopping)
        {
            g_autoptr(GError) error = nullptr;
            const gssize wrote = g_socket_send(client, data.data() + sent, data.size() - sent, m_cancel, &error);
            if (wrote <= 0)
            {
                return;
            }
            sent += static_cast<size_t>(wrote);
        }
    }

    void LlmApiServer::Serve(GSocket* client)
    {
        g_socket_set_timeout(client, ReadSeconds);
        std::string data;
        size_t headEnd = std::string::npos;
        while ((headEnd = HeaderEnd(data)) == std::string::npos)
        {
            if (data.size() > MaxHeaderBytes || !ReceiveSome(client, m_cancel, data))
            {
                return;
            }
        }
        const std::optional<HttpRequest> request = ParseHttpRequest(std::string_view(data).substr(0, headEnd));
        if (!request)
        {
            Send(client, LlmErrorResponse(400, "That is not a request this endpoint understands.", "invalid_request_error", "bad_request"));
            return;
        }
        if (!FromLocalClient(*request, m_port))
        {
            Send(client, LlmErrorResponse(403, "Only programs on this computer may use this endpoint.", "invalid_request_error", "forbidden"));
            return;
        }
        if (request->method == "GET" && request->path == "/v1/models")
        {
            const std::optional<std::vector<PeerView>> peers = m_sources.peers();
            if (!peers)
            {
                Send(client, LlmErrorResponse(503, "Gibson is busy.", "server_error", "busy", {{"Retry-After", "2"}}));
                return;
            }
            Send(client, HttpResponse(200, Json, LlmModelListJson(*peers)));
            return;
        }
        if (request->method != "POST" || !LlmRequestAllowed("POST", request->path))
        {
            Send(client, LlmErrorResponse(404, "No such endpoint.", "invalid_request_error", "not_found"));
            return;
        }
        const std::optional<size_t> length = ContentLength(*request);
        if (!length || request->headers.count("transfer-encoding") > 0)
        {
            Send(client, LlmErrorResponse(411, "A Content-Length is required.", "invalid_request_error", "length_required"));
            return;
        }
        if (*length > MaxLlmBodyBytes)
        {
            Send(client, LlmErrorResponse(413, "The request is too big.", "invalid_request_error", "too_large"));
            return;
        }
        if (ExpectsContinue(*request))
        {
            Send(client, "HTTP/1.1 100 Continue\r\n\r\n");
        }
        std::string body = data.substr(headEnd);
        while (body.size() < *length)
        {
            if (!ReceiveSome(client, m_cancel, body))
            {
                return;
            }
        }
        body.resize(*length);
        const std::optional<std::string> model = ModelOf(body);
        if (!model)
        {
            Send(client, LlmErrorResponse(400, "The request needs a \"model\".", "invalid_request_error", "missing_model"));
            return;
        }
        const auto pin = request->headers.find(NodeHeader);
        g_socket_set_timeout(client, WriteSeconds);
        Relay(client, *model, pin == request->headers.end() ? std::string_view{} : std::string_view(pin->second), request->method, request->path, body);
    }

    void LlmApiServer::Relay(GSocket* client, const std::string& model, std::string_view pin, const std::string& method, const std::string& path,
        const std::string& body)
    {
        std::set<std::string> tried;
        std::string lastError;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(LlmQueueWaitSeconds);
        while (!m_stopping)
        {
            const std::optional<std::vector<PeerView>> peers = m_sources.peers();
            if (!peers)
            {
                Send(client, LlmErrorResponse(503, "Gibson is busy.", "server_error", "busy", {{"Retry-After", "2"}}));
                return;
            }
            const std::vector<PeerView> nodes = LlmNodesFor(*peers, model, pin);
            if (nodes.empty())
            {
                const std::string where = pin.empty() ? "" : " on " + std::string(pin);
                Send(client, LlmErrorResponse(404, "No computer" + where + " serves the model '" + model + "'.", "invalid_request_error", "model_not_found"));
                return;
            }
            PeerView chosen;
            {
                std::unique_lock<std::mutex> lock(m_mutex);
                const std::vector<PeerView> usable = LlmCandidates(nodes, model, pin, m_inFlight, LlmPerNodeCap, tried, m_rotation++);
                if (usable.empty())
                {
                    const bool untried = std::any_of(nodes.begin(), nodes.end(), [&](const PeerView& node) { return tried.count(node.fingerprint) == 0; });
                    if (!untried || std::chrono::steady_clock::now() >= deadline)
                    {
                        lock.unlock();
                        Send(client, LlmErrorResponse(503, lastError.empty() ? "Every computer serving that model is busy." : lastError, "server_error",
                            "unavailable", {{"Retry-After", "5"}}));
                        return;
                    }
                    // A slot frees up when a request ends; look again then (or after a moment, the doors change too).
                    m_changed.wait_for(lock, std::chrono::seconds(1));
                    continue;
                }
                chosen = usable.front();
                ++m_inFlight[chosen.fingerprint];
            }
            std::string error;
            std::unique_ptr<LlmCall> call = m_sources.open(chosen, method, path, body, error);
            auto release = [&] {
                {
                    std::lock_guard<std::mutex> lock(m_mutex);
                    --m_inFlight[chosen.fingerprint];
                }
                m_changed.notify_all();
            };
            if (!call)
            {
                release();
                tried.insert(chosen.fingerprint);
                lastError = error;
                continue;
            }

            Active active{client, call.get()};
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                m_active.push_back(&active);
                if (m_stopping)
                {
                    call->Cancel();
                }
            }
            // The client hanging up stops the generation on the computer doing it.
            std::atomic<bool> finished{false};
            std::thread watcher([&] {
                while (!finished && !m_stopping)
                {
                    if (ClientGone(client, m_cancel))
                    {
                        call->Cancel();
                        return;
                    }
                }
            });
            bool wrote = false;
            bool alive = true;
            std::string piece;
            while (alive && call->Read(piece))
            {
                wrote = true;
                size_t sent = 0;
                while (sent < piece.size())
                {
                    g_autoptr(GError) failure = nullptr;
                    const gssize put = g_socket_send(client, piece.data() + sent, piece.size() - sent, m_cancel, &failure);
                    if (put <= 0)
                    {
                        alive = false;
                        call->Cancel();
                        break;
                    }
                    sent += static_cast<size_t>(put);
                }
            }
            const int outcome = call->Outcome();
            finished = true;
            watcher.join();
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                m_active.erase(std::find(m_active.begin(), m_active.end(), &active));
            }
            call.reset();
            release();
            if (wrote || outcome != 2 || !alive)
            {
                // Nothing to retry once the client has seen a byte; the connection closing ends the answer.
                return;
            }
            tried.insert(chosen.fingerprint);
            lastError = "The computer serving that model did not answer.";
        }
    }
}
