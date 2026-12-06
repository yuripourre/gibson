#include "Stdio.h"

#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace Gibson
{
    namespace
    {
        constexpr size_t ReadBytes = 64 * 1024;
        constexpr int FailureStatus = 1;
        constexpr int SendSeconds = 120;
        constexpr const char* ViaVerb = "VIA";

        // Where Gibson listens: next to its api.sock, in the runtime folder it uses.
        std::string DefaultSocketPath()
        {
            const char* explicitPath = std::getenv("GIBSON_SHARE_SOCKET");
            if (explicitPath != nullptr && *explicitPath != '\0')
            {
                return explicitPath;
            }
            std::string runtime;
            const char* env = std::getenv("XDG_RUNTIME_DIR");
            if (env != nullptr && *env != '\0')
            {
                runtime = env;
            }
            else
            {
                // A login that runs one command may not have set it.
                const std::string run = "/run/user/" + std::to_string(getuid());
                struct stat info{};
                if (stat(run.c_str(), &info) == 0 && S_ISDIR(info.st_mode))
                {
                    runtime = run;
                }
                else
                {
                    const char* home = std::getenv("HOME");
                    if (home == nullptr || *home == '\0')
                    {
                        // No place to look: a path built from nothing would be /.cache, which is not this user's.
                        return {};
                    }
                    runtime = std::string(home) + "/.cache";
                }
            }
            return runtime + "/gibson/share.sock";
        }

        bool WriteAll(int fd, const char* data, size_t length)
        {
            while (length > 0)
            {
                const ssize_t put = write(fd, data, length);
                if (put < 0 && errno == EINTR)
                {
                    continue;
                }
                if (put <= 0)
                {
                    return false;
                }
                data += put;
                length -= static_cast<size_t>(put);
            }
            return true;
        }

        // The login's origin as ssh tells it (SSH_CONNECTION: client address and port, server address and port).
        std::string Origin()
        {
            const char* connection = std::getenv("SSH_CONNECTION");
            if (connection == nullptr)
            {
                return {};
            }
            const std::string text = connection;
            return text.substr(0, text.find(' '));
        }

        // The frames Gibson speaks: four bytes of length, then fields joined by newlines.
        std::string ViaFrame(const std::string& origin)
        {
            const std::string payload = std::string(ViaVerb) + "\n" + origin;
            std::string frame(4, '\0');
            for (int i = 0; i < 4; ++i)
            {
                frame[static_cast<size_t>(i)] = static_cast<char>((payload.size() >> (8 * (3 - i))) & 0xff);
            }
            return frame + payload;
        }
    }

    int RunStdioBridge(const char* socketPath)
    {
        const std::string path = socketPath != nullptr ? std::string(socketPath) : DefaultSocketPath();
        if (path.empty())
        {
            std::fprintf(stderr, "gibson-attach: cannot tell where Gibson listens (no XDG_RUNTIME_DIR or HOME)\n");
            return FailureStatus;
        }
        sockaddr_un address{};
        address.sun_family = AF_UNIX;
        if (path.size() >= sizeof(address.sun_path))
        {
            std::fprintf(stderr, "gibson-attach: socket path is too long\n");
            return FailureStatus;
        }
        std::strcpy(address.sun_path, path.c_str());
        const int fd = socket(AF_UNIX, SOCK_STREAM, 0);
        if (fd < 0 || connect(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0)
        {
            std::fprintf(stderr, "gibson-attach: Gibson is not running for this user (no %s)\n", path.c_str());
            return FailureStatus;
        }
        // A Gibson that stops reading must not hold this process, and the login behind it, forever.
        const timeval sendLimit{SendSeconds, 0};
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &sendLimit, sizeof(sendLimit));
        const std::string via = ViaFrame(Origin());
        if (!WriteAll(fd, via.data(), via.size()))
        {
            return FailureStatus;
        }
        char buffer[ReadBytes];
        bool input = true;
        while (true)
        {
            pollfd waits[2] = {{fd, POLLIN, 0}, {input ? STDIN_FILENO : -1, POLLIN, 0}};
            if (poll(waits, 2, -1) < 0)
            {
                if (errno == EINTR)
                {
                    continue;
                }
                return FailureStatus;
            }
            if (waits[1].revents & (POLLIN | POLLHUP | POLLERR | POLLNVAL))
            {
                const ssize_t got = read(STDIN_FILENO, buffer, sizeof(buffer));
                if (got <= 0)
                {
                    // The other computer hung up: Gibson is told, and answers what is left.
                    input = false;
                    shutdown(fd, SHUT_WR);
                }
                else if (!WriteAll(fd, buffer, static_cast<size_t>(got)))
                {
                    return FailureStatus;
                }
            }
            if (waits[0].revents & (POLLIN | POLLHUP | POLLERR | POLLNVAL))
            {
                const ssize_t got = read(fd, buffer, sizeof(buffer));
                if (got <= 0)
                {
                    return 0;
                }
                if (!WriteAll(STDOUT_FILENO, buffer, static_cast<size_t>(got)))
                {
                    return FailureStatus;
                }
            }
        }
    }
}
