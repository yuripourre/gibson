#include "Pty.h"

#ifndef _WIN32

#include <fcntl.h>
#include <glib.h>
#include <poll.h>
#include "PosixPort.h"
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <thread>

namespace Gibson
{
    namespace
    {
        constexpr int ExecFailedStatus = 127;
        constexpr int PollMs = 100;
        constexpr int WriteTries = 20;
        constexpr int GraceMs = 1000;
        constexpr int StepMs = 25;

        winsize Window(int cols, int rows)
        {
            winsize window{};
            window.ws_col = static_cast<unsigned short>(cols);
            window.ws_row = static_cast<unsigned short>(rows);
            return window;
        }
    }

    Pty::~Pty()
    {
        Stop();
        if (m_master >= 0)
        {
            close(m_master);
        }
    }

    bool Pty::Start(const std::vector<std::string>& args, int cols, int rows)
    {
        std::vector<char*> argv;
        for (const std::string& arg : args)
        {
            argv.push_back(const_cast<char*>(arg.c_str()));
        }
        argv.push_back(nullptr);
        gchar** environment = g_get_environ();
        environment = g_environ_setenv(environment, "TERM", "xterm-256color", TRUE);
        environment = g_environ_setenv(environment, "COLORTERM", "truecolor", TRUE);
        // A browser attaching from inside a tmux client must not be refused.
        environment = g_environ_unsetenv(environment, "TMUX");

        winsize window = Window(cols, rows);
        m_pid = forkpty(&m_master, nullptr, nullptr, &window);
        if (m_pid == 0)
        {
            ExecWithEnvironment(argv[0], argv.data(), environment);
            _exit(ExecFailedStatus);
        }
        g_strfreev(environment);
        if (m_pid < 0)
        {
            return false;
        }
        fcntl(m_master, F_SETFL, fcntl(m_master, F_GETFL) | O_NONBLOCK);
        return true;
    }

    void Pty::Resize(int cols, int rows) const
    {
        winsize window = Window(cols, rows);
        ioctl(m_master, TIOCSWINSZ, &window);
    }

    bool Pty::Write(const std::string& data) const
    {
        size_t done = 0;
        for (int tries = 0; done < data.size() && tries < WriteTries;)
        {
            const ssize_t put = write(m_master, data.data() + done, data.size() - done);
            if (put > 0)
            {
                done += static_cast<size_t>(put);
                continue;
            }
            if (put < 0 && errno != EAGAIN && errno != EINTR)
            {
                return false;
            }
            ++tries;
            pollfd wait{m_master, POLLOUT, 0};
            poll(&wait, 1, PollMs);
        }
        return done == data.size();
    }

    long Pty::Read(char* buffer, size_t size) const
    {
        const ssize_t got = read(m_master, buffer, size);
        if (got > 0)
        {
            return got;
        }
        if (got < 0 && (errno == EAGAIN || errno == EINTR))
        {
            return 0;
        }
        return -1;
    }

    bool Pty::Reap()
    {
        if (m_reaped || m_pid <= 0)
        {
            return true;
        }
        int raw = 0;
        if (waitpid(m_pid, &raw, WNOHANG) != m_pid)
        {
            return false;
        }
        m_reaped = true;
        return true;
    }

    void Pty::Stop()
    {
        if (Reap())
        {
            return;
        }
        kill(-m_pid, SIGHUP);
        for (int waited = 0; waited < GraceMs; waited += StepMs)
        {
            if (Reap())
            {
                return;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(StepMs));
        }
        kill(-m_pid, SIGKILL);
        waitpid(m_pid, nullptr, 0);
        m_reaped = true;
    }
}

#endif
