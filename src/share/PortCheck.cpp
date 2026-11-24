#include "PortCheck.h"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <gio/gio.h>
#include <gio/gnetworking.h>

#include <algorithm>
#include <cerrno>

namespace Gibson
{
    namespace
    {
        // Tried at once.
        constexpr size_t Batch = 16;

#ifdef _WIN32
        using Socket = SOCKET;
        constexpr Socket NoSocket = INVALID_SOCKET;
        void CloseSocket(Socket s) { closesocket(s); }
        bool SetNonBlocking(Socket s)
        {
            u_long on = 1;
            return ioctlsocket(s, FIONBIO, &on) == 0;
        }
        bool InProgress() { return WSAGetLastError() == WSAEWOULDBLOCK; }
#else
        using Socket = int;
        constexpr Socket NoSocket = -1;
        void CloseSocket(Socket s) { close(s); }
        bool SetNonBlocking(Socket s)
        {
            const int flags = fcntl(s, F_GETFL, 0);
            return flags >= 0 && fcntl(s, F_SETFL, flags | O_NONBLOCK) == 0;
        }
        bool InProgress() { return errno == EINPROGRESS; }
#endif

        struct Attempt
        {
            uint16_t port{};
            Socket fd{NoSocket};
            bool open{};
        };

        // Whether the connect on `fd` went through (no error left on it).
        bool Connected(Socket fd)
        {
            int error = 0;
#ifdef _WIN32
            int length = sizeof error;
            return getsockopt(fd, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&error), &length) == 0 && error == 0;
#else
            socklen_t length = sizeof error;
            return getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &length) == 0 && error == 0;
#endif
        }

        void TryBatch(uint32_t address, std::vector<Attempt>& batch, int timeoutMs)
        {
            sockaddr_in to{};
            to.sin_family = AF_INET;
            to.sin_addr.s_addr = htonl(address);
            for (Attempt& attempt : batch)
            {
                attempt.fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
                if (attempt.fd == NoSocket || !SetNonBlocking(attempt.fd))
                {
                    continue;
                }
                to.sin_port = htons(attempt.port);
                if (connect(attempt.fd, reinterpret_cast<const sockaddr*>(&to), sizeof to) == 0)
                {
                    attempt.open = true;
                }
                else if (!InProgress())
                {
                    CloseSocket(attempt.fd);
                    attempt.fd = NoSocket;
                }
            }
            // Wait for them all together; whatever has not answered by then counts as closed.
#ifdef _WIN32
            fd_set writable, failed;
            FD_ZERO(&writable);
            FD_ZERO(&failed);
            for (const Attempt& attempt : batch)
            {
                if (attempt.fd != NoSocket && !attempt.open)
                {
                    FD_SET(attempt.fd, &writable);
                    FD_SET(attempt.fd, &failed);
                }
            }
            timeval wait{timeoutMs / 1000, (timeoutMs % 1000) * 1000};
            if (writable.fd_count > 0 && select(0, nullptr, &writable, &failed, &wait) > 0)
            {
                for (Attempt& attempt : batch)
                {
                    if (attempt.fd != NoSocket && FD_ISSET(attempt.fd, &writable) && Connected(attempt.fd))
                    {
                        attempt.open = true;
                    }
                }
            }
#else
            std::vector<pollfd> polls;
            std::vector<Attempt*> waiting;
            for (Attempt& attempt : batch)
            {
                if (attempt.fd != NoSocket && !attempt.open)
                {
                    polls.push_back({attempt.fd, POLLOUT, 0});
                    waiting.push_back(&attempt);
                }
            }
            const auto deadline = g_get_monotonic_time() + static_cast<gint64>(timeoutMs) * 1000;
            size_t left = polls.size();
            while (left > 0)
            {
                const gint64 remaining = (deadline - g_get_monotonic_time()) / 1000;
                if (remaining <= 0 || poll(polls.data(), polls.size(), static_cast<int>(remaining)) <= 0)
                {
                    break;
                }
                for (size_t i = 0; i < polls.size(); ++i)
                {
                    if (polls[i].fd >= 0 && polls[i].revents != 0)
                    {
                        waiting[i]->open = (polls[i].revents & POLLOUT) != 0 && Connected(polls[i].fd);
                        // Answered (open or refused): no need to wait for it again.
                        polls[i].fd = -1;
                        --left;
                    }
                }
            }
#endif
            for (Attempt& attempt : batch)
            {
                if (attempt.fd != NoSocket)
                {
                    CloseSocket(attempt.fd);
                    attempt.fd = NoSocket;
                }
            }
        }
    }

    std::vector<uint16_t> OpenTcpPorts(uint32_t address, const std::vector<uint16_t>& ports, int timeoutMs, const std::function<bool()>& stop)
    {
        g_networking_init();
        std::vector<uint16_t> open;
        for (size_t start = 0; start < ports.size(); start += Batch)
        {
            if (stop())
            {
                break;
            }
            std::vector<Attempt> batch;
            for (size_t i = start; i < std::min(ports.size(), start + Batch); ++i)
            {
                batch.push_back({ports[i]});
            }
            TryBatch(address, batch, timeoutMs);
            for (const Attempt& attempt : batch)
            {
                if (attempt.open)
                {
                    open.push_back(attempt.port);
                }
            }
        }
        std::sort(open.begin(), open.end());
        return open;
    }
}
