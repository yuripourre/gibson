#pragma once

// A stand-in for Ollama or llama-server: a TCP server on 127.0.0.1 answering the OpenAI paths.
//   GET  /v1/models                -> {"data":[{"id":...}]}
//   POST /v1/chat/completions      -> a chunked SSE answer, a piece every 20 ms; a body that says
//                                     "slow" never ends until the client goes away (cancelled becomes true)

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace Gibson::TestSupport
{
    class FakeLlmBackend
    {
    public:
        explicit FakeLlmBackend(std::vector<std::string> models = {"llama3.2:latest", "qwen2.5"})
            : m_models{std::move(models)}
        {
            m_listen = socket(AF_INET, SOCK_STREAM, 0);
            int on = 1;
            setsockopt(m_listen, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));
            sockaddr_in address{};
            address.sin_family = AF_INET;
            address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            address.sin_port = 0;
            bind(m_listen, reinterpret_cast<sockaddr*>(&address), sizeof(address));
            listen(m_listen, 16);
            socklen_t length = sizeof(address);
            getsockname(m_listen, reinterpret_cast<sockaddr*>(&address), &length);
            m_port = ntohs(address.sin_port);
            m_thread = std::thread([this] { Accept(); });
        }

        ~FakeLlmBackend()
        {
            m_stop = true;
            shutdown(m_listen, SHUT_RDWR);
            close(m_listen);
            m_thread.join();
            for (std::thread& worker : m_workers)
            {
                worker.join();
            }
        }

        uint16_t Port() const { return m_port; }
        std::string Url() const { return "http://127.0.0.1:" + std::to_string(m_port); }
        void SetModels(std::vector<std::string> models)
        {
            std::lock_guard<std::mutex> lock(m_lock);
            m_models = std::move(models);
        }
        // The last request received, whole (head and body).
        std::string LastRequest() const
        {
            std::lock_guard<std::mutex> lock(m_lock);
            return m_last;
        }
        int Requests() const { return m_requests; }

        std::atomic<bool> cancelled{false};
        std::atomic<bool> streaming{false};

    private:
        void Accept()
        {
            while (!m_stop)
            {
                const int client = accept(m_listen, nullptr, nullptr);
                if (client < 0)
                {
                    return;
                }
                m_workers.emplace_back([this, client] {
                    Serve(client);
                    close(client);
                });
            }
        }

        static bool SendAll(int fd, const std::string& data)
        {
            size_t sent = 0;
            while (sent < data.size())
            {
                const ssize_t n = send(fd, data.data() + sent, data.size() - sent, MSG_NOSIGNAL);
                if (n <= 0)
                {
                    return false;
                }
                sent += static_cast<size_t>(n);
            }
            return true;
        }

        void Serve(int fd)
        {
            std::string data;
            size_t headEnd = std::string::npos;
            char buffer[4096];
            while ((headEnd = data.find("\r\n\r\n")) == std::string::npos)
            {
                const ssize_t n = recv(fd, buffer, sizeof(buffer), 0);
                if (n <= 0)
                {
                    return;
                }
                data.append(buffer, static_cast<size_t>(n));
            }
            headEnd += 4;
            const size_t lengthAt = data.find("Content-Length: ");
            const size_t length = lengthAt == std::string::npos ? 0 : std::stoul(data.substr(lengthAt + 16));
            while (data.size() < headEnd + length)
            {
                const ssize_t n = recv(fd, buffer, sizeof(buffer), 0);
                if (n <= 0)
                {
                    return;
                }
                data.append(buffer, static_cast<size_t>(n));
            }
            {
                std::lock_guard<std::mutex> lock(m_lock);
                m_last = data;
            }
            ++m_requests;
            if (data.rfind("GET /v1/models", 0) == 0)
            {
                std::string body = "{\"object\":\"list\",\"data\":[";
                {
                    std::lock_guard<std::mutex> lock(m_lock);
                    for (size_t i = 0; i < m_models.size(); ++i)
                    {
                        body += (i ? "," : "") + std::string("{\"id\":\"") + m_models[i] + "\",\"object\":\"model\"}";
                    }
                }
                body += "]}";
                SendAll(fd, "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: " + std::to_string(body.size()) +
                    "\r\nConnection: close\r\n\r\n" + body);
                return;
            }
            const bool slow = data.find("slow", headEnd) != std::string::npos;
            if (!SendAll(fd, "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\nTransfer-Encoding: chunked\r\nConnection: close\r\n\r\n"))
            {
                return;
            }
            streaming = true;
            for (int i = 0; slow || i < 5; ++i)
            {
                const std::string piece = "data: " + std::to_string(i) + "\n\n";
                char size[16];
                snprintf(size, sizeof(size), "%zx\r\n", piece.size());
                if (!SendAll(fd, size + piece + "\r\n"))
                {
                    cancelled = true;
                    return;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
            }
            SendAll(fd, "0\r\n\r\n");
        }

        int m_listen{-1};
        uint16_t m_port{};
        std::atomic<bool> m_stop{false};
        std::atomic<int> m_requests{0};
        std::thread m_thread;
        std::vector<std::thread> m_workers;
        mutable std::mutex m_lock;
        std::vector<std::string> m_models;
        std::string m_last;
    };
}
