#include "handlers/ExecHandler.h"

#include "CommandLaunch.h"

#ifndef _WIN32
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <unistd.h>

#include "PosixPort.h"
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
        // A command started in a session of its own: how it ended, and ending it.
        class Child
        {
        public:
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

        protected:
            pid_t m_pid{};

        private:
            bool m_reaped{};
            int m_status{};
        };

        // Everything a child needs, made before the fork: only async-signal-safe
        // calls may run between fork and exec.
        struct Launch
        {
            explicit Launch(const std::vector<std::string>& args, bool terminal)
            {
                for (const std::string& arg : args)
                {
                    argv.push_back(const_cast<char*>(arg.c_str()));
                }
                argv.push_back(nullptr);
                environment = g_get_environ();
                if (terminal)
                {
                    environment = g_environ_setenv(environment, "TERM", TerminalType, TRUE);
                    environment = g_environ_setenv(environment, "COLORTERM", ColorTerminal, TRUE);
                }
            }
            ~Launch() { g_strfreev(environment); }
            Launch(const Launch&) = delete;
            Launch& operator=(const Launch&) = delete;

            std::vector<char*> argv;
            gchar** environment{};
        };

        void NonBlocking(int fd)
        {
            fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
        }

        // A command running in a pty of its own, in a session of its own.
        class Pty : public Child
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
                const Launch launch(args, true);
                winsize window{};
                window.ws_col = static_cast<unsigned short>(size.cols);
                window.ws_row = static_cast<unsigned short>(size.rows);
                m_pid = forkpty(&m_master, nullptr, nullptr, &window);
                if (m_pid == 0)
                {
                    ExecWithEnvironment(launch.argv[0], launch.argv.data(), launch.environment);
                    _exit(ExecFailedStatus);
                }
                if (m_pid < 0)
                {
                    return false;
                }
                NonBlocking(m_master);
                return true;
            }

            // A terminal's input has no end but the session's.
            void CloseInput() {}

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

        private:
            int m_master{-1};
        };

        // A command on pipes, in a session of its own: no terminal, so what is sent
        // reaches it byte for byte, and its error comes back apart from its output.
        class Piped : public Child
        {
        public:
            ~Piped()
            {
                for (int fd : {m_in, m_out, m_err})
                {
                    if (fd >= 0)
                    {
                        close(fd);
                    }
                }
            }

            bool Start(const std::vector<std::string>& args, const TerminalSize&)
            {
                const Launch launch(args, false);
                int in[2] = {-1, -1}, out[2] = {-1, -1}, err[2] = {-1, -1};
                auto shut = [](int (&pair)[2]) {
                    for (int& fd : pair)
                    {
                        if (fd >= 0)
                        {
                            close(fd);
                            fd = -1;
                        }
                    }
                };
                if (PipeCloseOnExec(in) != 0 || PipeCloseOnExec(out) != 0 || PipeCloseOnExec(err) != 0)
                {
                    shut(in);
                    shut(out);
                    shut(err);
                    return false;
                }
                m_pid = fork();
                if (m_pid == 0)
                {
                    // Its own session, so hanging up and killing reach all it started.
                    setsid();
                    sigset_t none;
                    sigemptyset(&none);
                    sigprocmask(SIG_SETMASK, &none, nullptr);
                    signal(SIGPIPE, SIG_DFL);
                    dup2(in[0], STDIN_FILENO);
                    dup2(out[1], STDOUT_FILENO);
                    dup2(err[1], STDERR_FILENO);
                    ExecWithEnvironment(launch.argv[0], launch.argv.data(), launch.environment);
                    _exit(ExecFailedStatus);
                }
                close(in[0]);
                close(out[1]);
                close(err[1]);
                if (m_pid < 0)
                {
                    close(in[1]);
                    close(out[0]);
                    close(err[0]);
                    return false;
                }
                m_in = in[1];
                m_out = out[0];
                m_err = err[0];
                NonBlocking(m_in);
                NonBlocking(m_out);
                NonBlocking(m_err);
                return true;
            }

            int Out() const { return m_out; }
            int Err() const { return m_err; }

            // Pipes have no window.
            void Resize(const TerminalSize&) const {}

            // Writes it all, giving up when `stop` is set. Input the command no longer
            // reads (it closed its input) is dropped, and the command goes on.
            bool Feed(const std::string& data, const std::atomic<bool>& stop) const
            {
                size_t done = 0;
                while (m_in >= 0 && done < data.size() && !stop)
                {
                    // A reader gone is EPIPE, not a SIGPIPE: GLib's sockets ignore that signal
                    // for the whole process, and Gibson talks through them before any of this runs.
                    const ssize_t put = write(m_in, data.data() + done, data.size() - done);
                    if (put > 0)
                    {
                        done += static_cast<size_t>(put);
                        continue;
                    }
                    if (put < 0 && errno == EPIPE)
                    {
                        return true;
                    }
                    if (put < 0 && errno != EAGAIN && errno != EINTR)
                    {
                        return false;
                    }
                    pollfd wait{m_in, POLLOUT, 0};
                    poll(&wait, 1, PollMs);
                }
                return true;
            }

            // The end of its input: it reads end of file.
            void CloseInput()
            {
                if (m_in >= 0)
                {
                    close(m_in);
                    m_in = -1;
                }
            }

        private:
            int m_in{-1};
            int m_out{-1};
            int m_err{-1};
        };

        // Sends what a piped command writes to its output and its error, until both
        // close and it has ended, or the other side goes. True when it ended by itself.
        bool Pump(Piped& run, Channel& channel, const std::atomic<bool>& peerGone, int& status)
        {
            std::vector<char> buffer(MaxExecChunkBytes);
            bool open[2] = {true, true};
            const ExecOutput::Kind kinds[2] = {ExecOutput::Kind::Data, ExecOutput::Kind::ErrorData};
            bool failed = false;
            // Forwards what one stream has now; false when it has nothing more now.
            auto forward = [&](int which) {
                const int fd = which == 0 ? run.Out() : run.Err();
                const ssize_t got = read(fd, buffer.data(), buffer.size());
                if (got > 0)
                {
                    ExecOutput out;
                    out.kind = kinds[which];
                    out.data.assign(buffer.data(), static_cast<size_t>(got));
                    failed = !WriteExecOutput(channel, out);
                    return !failed;
                }
                if (got < 0 && (errno == EAGAIN || errno == EINTR))
                {
                    return false;
                }
                open[which] = false;
                return false;
            };
            while (!peerGone && !failed && (open[0] || open[1]))
            {
                pollfd wait[2];
                int which[2];
                nfds_t count = 0;
                for (int k = 0; k < 2; k++)
                {
                    if (open[k])
                    {
                        wait[count] = {k == 0 ? run.Out() : run.Err(), POLLIN, 0};
                        which[count++] = k;
                    }
                }
                if (poll(wait, count, PollMs) > 0)
                {
                    for (nfds_t i = 0; i < count; i++)
                    {
                        if (wait[i].revents != 0)
                        {
                            while (forward(which[i]))
                            {
                            }
                        }
                    }
                    continue;
                }
                // Ended, while something it started still holds its output: what is left, then on.
                if (run.Reap(status))
                {
                    for (int k = 0; k < 2; k++)
                    {
                        while (open[k] && forward(k))
                        {
                        }
                    }
                    break;
                }
            }
            if (peerGone || failed)
            {
                return false;
            }
            // Its output closed: it ends when it ends, as it would over ssh.
            while (!peerGone && !run.Reap(status))
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(ExitPollMs));
            }
            return !peerGone;
        }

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

            // A console's input has no end but the session's.
            void CloseInput() {}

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

        // Reads what the other computer sends into the command: typed into its terminal,
        // or straight into its input on pipes.
        template <typename Runner>
        void ReadInput(Runner& run, Channel& channel, std::atomic<bool>& gone)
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
                    run.Resize(input.size);
                }
                else if (input.kind == ExecInput::Kind::EndOfInput)
                {
                    run.CloseInput();
                }
                else if (!run.Feed(input.data, gone))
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

    namespace
    {
        // Runs the request on `run` (a terminal, or pipes) and streams it to the other computer.
        template <typename Runner>
        BulkNext Serve(Runner& run, BulkSession& session, const ExecRequest& request)
        {
            Channel& channel = session.channel;
            const ExecSettings& settings = session.services.exec;
            const std::string shell = ChooseShell(g_getenv("SHELL"));
#ifdef _WIN32
            const std::string unit = "gibson-remote-" + std::to_string(GetCurrentProcessId()) + "-" + std::to_string(++g_unitCounter);
#else
            const std::string unit = "gibson-remote-" + std::to_string(getpid()) + "-" + std::to_string(++g_unitCounter);
#endif
            const std::string script = RemoteScript(request.cwd, request.command, shell, g_get_home_dir());
#ifdef _WIN32
            const std::vector<std::string> argv = {shell, "-NoLogo", request.command.empty() ? "-NoExit" : "-NoProfile", "-Command", script};
            if (!run.Start(argv, {request.cols, request.rows}))
#else
            if (!run.Start(RemoteArgv(shell, script, unit, settings.useScope, !request.pipes), {request.cols, request.rows}))
#endif
            {
                channel.WriteFrame({"ERR", CannotStart});
                return BulkNext::Continue;
            }
            if (settings.started)
            {
                settings.started(session.peer, request.name);
            }
            // Nothing times out while the command is quiet: the keepalive ends dead links.
            channel.SetIdleForever();

            std::atomic<bool> gone{false};
            int status = 0;
            bool ended = false;
            if (channel.WriteFrame({"OK"}))
            {
                std::thread reader([&] { ReadInput(run, channel, gone); });
                ended = Pump(run, channel, gone, status);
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
            run.Stop(unit, settings.useScope);
            return BulkNext::End;
        }
    }

    BulkNext ExecHandler::Handle(BulkSession& session, const Fields& request)
    {
        Channel& channel = session.channel;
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
        if (parsed->pipes)
        {
#ifdef _WIN32
            channel.WriteFrame({"ERR", ExecPipesUnsupported});
            return BulkNext::Continue;
#else
            Piped piped;
            return Serve(piped, session, *parsed);
#endif
        }
        Pty pty;
        return Serve(pty, session, *parsed);
    }
}
