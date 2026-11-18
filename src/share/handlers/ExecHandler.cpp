#include "handlers/ExecHandler.h"

#include "CommandLaunch.h"

#ifndef _WIN32
#include <fcntl.h>
#include <poll.h>
#include <pty.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <unistd.h>
#else
#include "WinPort.h"
#include <windows.h>
#include <algorithm>
#endif

#include <glib.h>

#include <atomic>
#include <cerrno>
#include <chrono>
#include <thread>
#include <vector>

namespace Gibson
{
    namespace
    {
        constexpr int PollMs = 200;
        constexpr int ExitGraceMs = 2000;
        constexpr int ExitPollMs = 50;
        constexpr int SignalExitBase = 128;
        constexpr int ExecFailedStatus = 127;
        constexpr const char* TerminalType = "xterm-256color";
        constexpr const char* ColorTerminal = "truecolor";

        std::atomic<unsigned> g_unitCounter{0};

        // Reasons a request is refused, as the other computer is told.
        constexpr const char* TooMany = "That computer is running too many remote commands.";
        constexpr const char* BadRequest = "bad request";
        constexpr const char* CannotStart = "Cannot start the command there.";

#ifndef _WIN32
        // A command running in a pty of its own, in a session of its own.
        class Pty
        {
        public:
            ~Pty()
            {
                if (m_master >= 0)
                {
                    close(m_master);
                }
            }

            bool Start(const std::vector<std::string>& args, const TerminalSize& size)
            {
                // Everything the child needs is made before the fork: only
                // async-signal-safe calls may run between fork and exec.
                std::vector<char*> argv;
                for (const std::string& arg : args)
                {
                    argv.push_back(const_cast<char*>(arg.c_str()));
                }
                argv.push_back(nullptr);
                gchar** environment = g_get_environ();
                environment = g_environ_setenv(environment, "TERM", TerminalType, TRUE);
                environment = g_environ_setenv(environment, "COLORTERM", ColorTerminal, TRUE);

                winsize window{};
                window.ws_col = static_cast<unsigned short>(size.cols);
                window.ws_row = static_cast<unsigned short>(size.rows);
                m_pid = forkpty(&m_master, nullptr, nullptr, &window);
                if (m_pid == 0)
                {
                    execvpe(argv[0], argv.data(), environment);
                    _exit(ExecFailedStatus);
                }
                g_strfreev(environment);
                if (m_pid < 0)
                {
                    return false;
                }
                const int flags = fcntl(m_master, F_GETFL);
                fcntl(m_master, F_SETFL, flags | O_NONBLOCK);
                return true;
            }

            int Master() const { return m_master; }

            void Resize(const TerminalSize& size) const
            {
                winsize window{};
                window.ws_col = static_cast<unsigned short>(size.cols);
                window.ws_row = static_cast<unsigned short>(size.rows);
                ioctl(m_master, TIOCSWINSZ, &window);
            }

            // Writes it all, giving up when `stop` is set.
            bool Feed(const std::string& data, const std::atomic<bool>& stop) const
            {
                size_t done = 0;
                while (done < data.size() && !stop)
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
                    pollfd wait{m_master, POLLOUT, 0};
                    poll(&wait, 1, PollMs);
                }
                return done == data.size();
            }

            // True when the command has ended; `status` is its exit code.
            bool Reap(int& status)
            {
                if (m_reaped)
                {
                    status = m_status;
                    return true;
                }
                int raw = 0;
                if (waitpid(m_pid, &raw, WNOHANG) != m_pid)
                {
                    return false;
                }
                m_reaped = true;
                m_status = WIFEXITED(raw) ? WEXITSTATUS(raw) : SignalExitBase + WTERMSIG(raw);
                status = m_status;
                return true;
            }

            // Hangs up the whole session, then kills what is left of it.
            void Stop(const std::string& unit, bool useScope)
            {
                int status = 0;
                if (Reap(status))
                {
                    return;
                }
                kill(-m_pid, SIGHUP);
                for (int waited = 0; waited < ExitGraceMs; waited += ExitPollMs)
                {
                    if (Reap(status))
                    {
                        return;
                    }
                    std::this_thread::sleep_for(std::chrono::milliseconds(ExitPollMs));
                }
                kill(-m_pid, SIGKILL);
                if (useScope)
                {
                    const char* kill_scope[] = {"systemctl", "--user", "kill", "--signal=SIGKILL", nullptr, nullptr};
                    const std::string scope = unit + ".scope";
                    kill_scope[4] = scope.c_str();
                    g_spawn_async(nullptr, const_cast<char**>(kill_scope), nullptr,
                        static_cast<GSpawnFlags>(G_SPAWN_SEARCH_PATH | G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL), nullptr, nullptr,
                        nullptr, nullptr);
                }
                waitpid(m_pid, nullptr, 0);
                m_reaped = true;
            }

        private:
            int m_master{-1};
            pid_t m_pid{};
            bool m_reaped{};
            int m_status{};
        };

        // Sends what the command wrote, until it ends or the other side goes.
        // True when the command ended by itself.
        bool Pump(Pty& pty, Channel& channel, const std::atomic<bool>& peerGone, int& status)
        {
            std::vector<char> buffer(MaxExecChunkBytes);
            bool ended = false;
            auto forward = [&]() {
                // False when nothing more can be read right now.
                const ssize_t got = read(pty.Master(), buffer.data(), buffer.size());
                if (got > 0)
                {
                    ExecOutput out;
                    out.kind = ExecOutput::Kind::Data;
                    out.data.assign(buffer.data(), static_cast<size_t>(got));
                    return WriteExecOutput(channel, out);
                }
                if (got < 0 && (errno == EAGAIN || errno == EINTR))
                {
                    return false;
                }
                // End of file, or EIO once every holder of the terminal is gone.
                ended = true;
                return false;
            };
            while (!peerGone && !ended)
            {
                pollfd wait{pty.Master(), POLLIN, 0};
                const int ready = poll(&wait, 1, PollMs);
                if (ready > 0)
                {
                    if (!forward() && !ended && channel.Closed())
                    {
                        return false;
                    }
                    continue;
                }
                if (pty.Reap(status))
                {
                    // The command is gone; send what it left behind.
                    while (forward())
                    {
                    }
                    ended = true;
                }
            }
            if (!ended)
            {
                return false;
            }
            // Wait for the exit status of a command whose terminal closed.
            for (int waited = 0; waited <= ExitGraceMs && !pty.Reap(status); waited += ExitPollMs)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(ExitPollMs));
            }
            return !peerGone;
        }
#else
        class Pty
        {
        public:
            ~Pty()
            {
                if (m_console != nullptr)
                {
                    ClosePseudoConsole(m_console);
                }
                for (HANDLE handle : {m_input, m_output})
                {
                    if (handle != nullptr && handle != INVALID_HANDLE_VALUE)
                    {
                        CloseHandle(handle);
                    }
                }
                if (m_process != nullptr)
                {
                    CloseHandle(m_process);
                }
            }

            bool Start(const std::vector<std::string>& args, const TerminalSize& size)
            {
                if (args.empty())
                {
                    return false;
                }
                SECURITY_ATTRIBUTES inherit{};
                inherit.nLength = sizeof(inherit);
                inherit.bInheritHandle = TRUE;
                HANDLE inputRead = nullptr;
                HANDLE outputWrite = nullptr;
                if (!CreatePipe(&inputRead, &m_input, &inherit, 0) || !CreatePipe(&m_output, &outputWrite, &inherit, 0))
                {
                    return false;
                }
                COORD window{};
                window.X = static_cast<SHORT>(std::max(size.cols, 1));
                window.Y = static_cast<SHORT>(std::max(size.rows, 1));
                if (FAILED(CreatePseudoConsole(window, inputRead, outputWrite, 0, &m_console)))
                {
                    CloseHandle(inputRead);
                    CloseHandle(outputWrite);
                    return false;
                }
                CloseHandle(inputRead);
                CloseHandle(outputWrite);
                STARTUPINFOEXW startup{};
                startup.StartupInfo.cb = sizeof(startup);
                SIZE_T bytes = 0;
                InitializeProcThreadAttributeList(nullptr, 1, 0, &bytes);
                startup.lpAttributeList = static_cast<PPROC_THREAD_ATTRIBUTE_LIST>(HeapAlloc(GetProcessHeap(), 0, bytes));
                if (startup.lpAttributeList == nullptr || !InitializeProcThreadAttributeList(startup.lpAttributeList, 1, 0, &bytes) ||
                    !UpdateProcThreadAttribute(startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE, m_console, sizeof(m_console), nullptr, nullptr))
                {
                    return false;
                }
                std::wstring command = CommandLine(args);
                PROCESS_INFORMATION process{};
                const BOOL started = CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, EXTENDED_STARTUPINFO_PRESENT | CREATE_UNICODE_ENVIRONMENT,
                    nullptr, nullptr, &startup.StartupInfo, &process);
                DeleteProcThreadAttributeList(startup.lpAttributeList);
                HeapFree(GetProcessHeap(), 0, startup.lpAttributeList);
                if (!started)
                {
                    return false;
                }
                m_process = process.hProcess;
                m_pid = process.dwProcessId;
                CloseHandle(process.hThread);
                return true;
            }

            void Resize(const TerminalSize& size) const
            {
                COORD window{};
                window.X = static_cast<SHORT>(std::max(size.cols, 1));
                window.Y = static_cast<SHORT>(std::max(size.rows, 1));
                if (m_console != nullptr)
                {
                    ResizePseudoConsole(m_console, window);
                }
            }

            bool Feed(const std::string& data, const std::atomic<bool>& stop) const
            {
                size_t done = 0;
                while (done < data.size() && !stop)
                {
                    DWORD wrote = 0;
                    if (!WriteFile(m_input, data.data() + done, static_cast<DWORD>(data.size() - done), &wrote, nullptr) || wrote == 0)
                    {
                        return false;
                    }
                    done += wrote;
                }
                return done == data.size();
            }

            bool Reap(int& status)
            {
                if (m_reaped)
                {
                    status = m_status;
                    return true;
                }
                if (m_process == nullptr || WaitForSingleObject(m_process, 0) != WAIT_OBJECT_0)
                {
                    return false;
                }
                DWORD code = static_cast<DWORD>(ExecFailedStatus);
                GetExitCodeProcess(m_process, &code);
                m_reaped = true;
                m_status = static_cast<int>(code);
                status = m_status;
                return true;
            }

            void Stop(const std::string&, bool)
            {
                int status = 0;
                if (Reap(status) || m_pid == 0)
                {
                    return;
                }
                KillProcessTree(m_pid);
                if (m_process != nullptr)
                {
                    WaitForSingleObject(m_process, ExitGraceMs);
                }
                m_reaped = true;
            }

            bool Pending() const
            {
                DWORD available = 0;
                return m_output != nullptr && PeekNamedPipe(m_output, nullptr, 0, nullptr, &available, nullptr) && available > 0;
            }

            int Read(char* buffer, size_t length) const
            {
                DWORD available = 0;
                if (m_output == nullptr || !PeekNamedPipe(m_output, nullptr, 0, nullptr, &available, nullptr))
                {
                    return 0;
                }
                if (available == 0)
                {
                    return -1;
                }
                DWORD got = 0;
                if (!ReadFile(m_output, buffer, static_cast<DWORD>(std::min(length, static_cast<size_t>(available))), &got, nullptr))
                {
                    return 0;
                }
                return static_cast<int>(got);
            }

        private:
            HANDLE m_input{nullptr};
            HANDLE m_output{nullptr};
            HANDLE m_process{nullptr};
            HPCON m_console{nullptr};
            DWORD m_pid{};
            mutable bool m_reaped{};
            mutable int m_status{};
        };

        bool Pump(Pty& pty, Channel& channel, const std::atomic<bool>& peerGone, int& status)
        {
            std::vector<char> buffer(MaxExecChunkBytes);
            bool ended = false;
            while (!peerGone && !ended)
            {
                if (!pty.Pending())
                {
                    if (pty.Reap(status))
                    {
                        char rest[4096];
                        int got = 0;
                        while ((got = pty.Read(rest, sizeof(rest))) > 0)
                        {
                            ExecOutput out;
                            out.kind = ExecOutput::Kind::Data;
                            out.data.assign(rest, static_cast<size_t>(got));
                            WriteExecOutput(channel, out);
                        }
                        ended = true;
                    }
                    else
                    {
                        Sleep(PollMs);
                    }
                    continue;
                }
                const int got = pty.Read(buffer.data(), buffer.size());
                if (got > 0)
                {
                    ExecOutput out;
                    out.kind = ExecOutput::Kind::Data;
                    out.data.assign(buffer.data(), static_cast<size_t>(got));
                    if (!WriteExecOutput(channel, out) && channel.Closed())
                    {
                        return false;
                    }
                    continue;
                }
                ended = got == 0;
            }
            for (int waited = 0; waited <= ExitGraceMs && !pty.Reap(status); waited += ExitPollMs)
            {
                Sleep(ExitPollMs);
            }
            return !peerGone && ended;
        }
#endif

        // Reads what the other computer types into `pty`.
        void ReadInput(Pty& pty, Channel& channel, std::atomic<bool>& gone)
        {
            ExecInput input;
            while (!gone && ReadExecInput(channel, input))
            {
                if (input.kind == ExecInput::Kind::Hangup)
                {
                    break;
                }
                if (input.kind == ExecInput::Kind::Size)
                {
                    pty.Resize(input.size);
                }
                else if (!pty.Feed(input.data, gone))
                {
                    break;
                }
            }
            gone = true;
        }

        // Keeps the count of running commands for as long as one runs.
        class RunningCount
        {
        public:
            explicit RunningCount(std::atomic<int>& count)
                : m_count{count}
            {
                ++m_count;
            }
            ~RunningCount() { --m_count; }
            RunningCount(const RunningCount&) = delete;
            RunningCount& operator=(const RunningCount&) = delete;

        private:
            std::atomic<int>& m_count;
        };
    }

    BulkNext CommandsHandler::Handle(BulkSession& session, const Fields&)
    {
        const bool written = session.channel.WriteFrame(EncodeCommandList(session.services.commands.Get()));
        return written ? BulkNext::Continue : BulkNext::End;
    }

    BulkNext ExecHandler::Handle(BulkSession& session, const Fields& request)
    {
        Channel& channel = session.channel;
        const ExecSettings& settings = session.services.exec;
        // Whether remote commands are on is the plugin's gate (ExecPlugin).
        const std::optional<ExecRequest> parsed = ParseExecRequest(request);
        if (!parsed)
        {
            channel.WriteFrame({"ERR", BadRequest});
            return BulkNext::Continue;
        }
        if (m_running >= MaxRemoteSessions)
        {
            channel.WriteFrame({"ERR", TooMany});
            return BulkNext::Continue;
        }
        RunningCount counted(m_running);

        const std::string shell = ChooseShell(g_getenv("SHELL"));
#ifdef _WIN32
        const std::string unit = "gibson-remote-" + std::to_string(GetCurrentProcessId()) + "-" + std::to_string(++g_unitCounter);
#else
        const std::string unit = "gibson-remote-" + std::to_string(getpid()) + "-" + std::to_string(++g_unitCounter);
#endif
        const std::string script = RemoteScript(parsed->cwd, parsed->command, shell, g_get_home_dir());
        Pty pty;
#ifdef _WIN32
        const std::vector<std::string> argv = {shell, "-NoLogo", parsed->command.empty() ? "-NoExit" : "-NoProfile", "-Command", script};
        if (!pty.Start(argv, {parsed->cols, parsed->rows}))
#else
        if (!pty.Start(RemoteArgv(shell, script, unit, settings.useScope), {parsed->cols, parsed->rows}))
#endif
        {
            channel.WriteFrame({"ERR", CannotStart});
            return BulkNext::Continue;
        }
        if (settings.started)
        {
            settings.started(session.peer, parsed->name);
        }
        // Nothing times out while the command is quiet: the keepalive ends dead links.
        channel.SetIdleForever();

        std::atomic<bool> gone{false};
        int status = 0;
        bool ended = false;
        if (channel.WriteFrame({"OK"}))
        {
            std::thread reader([&] { ReadInput(pty, channel, gone); });
            ended = Pump(pty, channel, gone, status);
            if (ended)
            {
                ExecOutput out;
                out.kind = ExecOutput::Kind::Exit;
                out.exitCode = status;
                WriteExecOutput(channel, out);
            }
            gone = true;
            channel.Close();
            reader.join();
        }
        pty.Stop(unit, settings.useScope);
        return BulkNext::End;
    }
}
