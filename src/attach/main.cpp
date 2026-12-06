// gibson-attach <socket>: the terminal end of a command running on another
// computer. Gibson holds the encrypted connection; this only relays the
// keyboard and the screen over a local socket that only the user can open.

#include "AttachWire.h"
#include "Stdio.h"

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <termios.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <string>

namespace
{
    using namespace Gibson;

    constexpr size_t ReadBytes = 16 * 1024;
    constexpr int FailureStatus = 1;
    constexpr int UsageStatus = 2;
    constexpr int ExitStatusMask = 0xff;
    constexpr const char* Dim = "\033[2m";
    constexpr const char* Reset = "\033[0m";

    // The write end of the pipe SIGWINCH is noted on.
    volatile sig_atomic_t ResizeWriteFd = -1;

    void NoteResize(int)
    {
        const int saved = errno;
        const char byte = 1;
        if (ResizeWriteFd >= 0)
        {
            [[maybe_unused]] const ssize_t ignored = write(ResizeWriteFd, &byte, 1);
        }
        errno = saved;
    }

    class RawTerminal
    {
    public:
        RawTerminal()
        {
            if (isatty(STDIN_FILENO) && tcgetattr(STDIN_FILENO, &m_saved) == 0)
            {
                termios raw = m_saved;
                cfmakeraw(&raw);
                m_active = tcsetattr(STDIN_FILENO, TCSANOW, &raw) == 0;
            }
        }
        ~RawTerminal() { Restore(); }
        RawTerminal(const RawTerminal&) = delete;
        RawTerminal& operator=(const RawTerminal&) = delete;

        void Restore()
        {
            if (m_active)
            {
                tcsetattr(STDIN_FILENO, TCSANOW, &m_saved);
                m_active = false;
            }
        }

    private:
        termios m_saved{};
        bool m_active{};
    };

    bool WriteAll(int fd, const char* data, size_t length)
    {
        while (length > 0)
        {
            const ssize_t put = write(fd, data, length);
            if (put < 0)
            {
                if (errno == EINTR)
                {
                    continue;
                }
                return false;
            }
            data += put;
            length -= static_cast<size_t>(put);
        }
        return true;
    }

    int Connect(const char* path)
    {
        sockaddr_un address{};
        address.sun_family = AF_UNIX;
        if (std::strlen(path) >= sizeof(address.sun_path))
        {
            return -1;
        }
        std::strcpy(address.sun_path, path);
        const int fd = socket(AF_UNIX, SOCK_STREAM, 0);
        if (fd >= 0)
        {
            fcntl(fd, F_SETFD, FD_CLOEXEC);
        }
        if (fd >= 0 && connect(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0)
        {
            close(fd);
            return -1;
        }
        return fd;
    }

    bool SendSize(int socketFd)
    {
        winsize window{};
        if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &window) != 0 || window.ws_col == 0 || window.ws_row == 0)
        {
            return true;
        }
        const std::string frame = EncodeAttachFrame(AttachSize, SizePayload(window.ws_col, window.ws_row));
        return WriteAll(socketFd, frame.data(), frame.size());
    }

    int Say(const std::string& text, int status)
    {
        const std::string line = std::string("\r\n") + Dim + text + Reset + "\r\n";
        WriteAll(STDOUT_FILENO, line.data(), line.size());
        return status;
    }
}

int main(int argc, char** argv)
{
    // What sshd runs when another computer logs in to reach this one's Gibson.
    if (argc >= 2 && std::strcmp(argv[1], "--stdio") == 0)
    {
        return Gibson::RunStdioBridge(argc > 2 ? argv[2] : nullptr);
    }
    if (argc != 2)
    {
        std::fprintf(stderr, "usage: gibson-attach <socket> | gibson-attach --stdio [socket]\n");
        return UsageStatus;
    }
    const int socketFd = Connect(argv[1]);
    if (socketFd < 0)
    {
        std::fprintf(stderr, "gibson-attach: cannot reach Gibson at %s\n", argv[1]);
        return FailureStatus;
    }

    // A resized window: the handler wakes the loop through a pipe (signalfd is Linux's alone).
    int resizePipe[2] = {-1, -1};
    if (pipe(resizePipe) == 0)
    {
        for (const int end : resizePipe)
        {
            fcntl(end, F_SETFD, FD_CLOEXEC);
            fcntl(end, F_SETFL, fcntl(end, F_GETFL) | O_NONBLOCK);
        }
        ResizeWriteFd = resizePipe[1];
        struct sigaction onResize{};
        onResize.sa_handler = NoteResize;
        sigemptyset(&onResize.sa_mask);
        onResize.sa_flags = SA_RESTART;
        sigaction(SIGWINCH, &onResize, nullptr);
    }
    const int signals = resizePipe[0];

    RawTerminal terminal;
    if (!SendSize(socketFd))
    {
        return FailureStatus;
    }

    AttachDecoder decoder;
    std::string computer = "the other computer";
    bool typing = true;
    char buffer[ReadBytes];
    while (true)
    {
        pollfd waits[3] = {{socketFd, POLLIN, 0}, {typing ? STDIN_FILENO : -1, POLLIN, 0}, {signals, POLLIN, 0}};
        if (poll(waits, 3, -1) < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }
            return FailureStatus;
        }
        if (waits[2].revents & POLLIN)
        {
            char drained[64];
            bool resized = false;
            while (read(signals, drained, sizeof(drained)) > 0)
            {
                resized = true;
            }
            if (resized && !SendSize(socketFd))
            {
                return FailureStatus;
            }
        }
        if (waits[1].revents & (POLLIN | POLLHUP))
        {
            const ssize_t got = read(STDIN_FILENO, buffer, sizeof(buffer));
            if (got <= 0)
            {
                typing = false;
            }
            else
            {
                const std::string frame = EncodeAttachFrame(AttachInput, std::string_view(buffer, static_cast<size_t>(got)));
                if (!WriteAll(socketFd, frame.data(), frame.size()))
                {
                    return Say("[connection to Gibson lost]", FailureStatus);
                }
            }
        }
        if (waits[0].revents & (POLLIN | POLLHUP))
        {
            const ssize_t got = read(socketFd, buffer, sizeof(buffer));
            if (got <= 0)
            {
                terminal.Restore();
                return Say("[connection to " + computer + " lost]", FailureStatus);
            }
            decoder.Feed(buffer, static_cast<size_t>(got));
            AttachFrame frame;
            while (decoder.Next(frame))
            {
                switch (frame.type)
                {
                case AttachName:
                    computer = frame.payload;
                    break;
                case AttachOutput:
                    WriteAll(STDOUT_FILENO, frame.payload.data(), frame.payload.size());
                    break;
                case AttachFailure:
                    terminal.Restore();
                    return Say("[" + frame.payload + "]", FailureStatus);
                case AttachExit:
                {
                    const int code = ParseExitPayload(frame.payload).value_or(FailureStatus);
                    terminal.Restore();
                    return Say("[ended on " + computer + " with " + std::to_string(code) + "]", code & ExitStatusMask);
                }
                default:
                    break;
                }
            }
            if (decoder.Broken())
            {
                terminal.Restore();
                return Say("[Gibson sent something this bridge does not understand]", FailureStatus);
            }
        }
    }
}
