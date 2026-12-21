#include "handlers/GenHandler.h"

#include "CommandLaunch.h"
#include "Generation.h"
#include "Names.h"
#include "RemoteExec.h"
#include "ShareClock.h"

#ifndef _WIN32
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "PosixPort.h"
#else
#include "WinPort.h"
#include <windows.h>
#include <algorithm>
#endif

#include <glib.h>
#include <glib/gstdio.h>

#include <atomic>
#include <cerrno>
#include <chrono>
#include <iostream>
#include <thread>
#include <vector>

namespace Gibson
{
    namespace
    {
        constexpr int PollMs = 200;
        constexpr int StopGraceMs = 2000;
        constexpr int ExitPollMs = 50;
        // What is still in the pipe once the worker is gone gets this long to arrive.
        constexpr int DrainMs = 1000;
        constexpr int SignalExitBase = 128;
        constexpr int ExecFailedStatus = 127;
        constexpr int FolderMode = 0700;
        constexpr int FileMode = 0600;
        // Descriptors the child keeps: stdin, stdout, stderr, and the two the script hands on.
        constexpr int ScriptOut = 3;
        constexpr int ScriptErr = 4;
        constexpr int FirstFreeFd = 10;
        constexpr size_t ReadBytes = 16 * 1024;
        constexpr const char* JobTemplate = "XXXXXX";
        constexpr const char* InputsFolder = "inputs";
        constexpr const char* OutFolder = "out";
        constexpr const char* SpecFile = "spec.json";

        // Reasons, as the other computer is told.
        constexpr const char* Busy = "Busy with another job.";
        constexpr const char* NoFolder = "Cannot make a job folder on that computer.";
        constexpr const char* CannotStart = "Cannot start the generator on that computer.";
        constexpr const char* Cancelled = "Cancelled.";
        constexpr const char* StoppedHere = "Stopped by that computer's user.";

        enum class Ending
        {
            Exited,
            Stopped,
            TimedOut,
            // A callback said no more (its output was too much, or it could not be passed on).
            Refused,
        };

#ifndef _WIN32
        // The worker, in a session of its own so the whole group can be stopped.
        class Worker
        {
        public:
            ~Worker()
            {
                Stop();
                for (int fd : {m_out, m_err})
                {
                    if (fd >= 0)
                    {
                        close(fd);
                    }
                }
            }

            // `wantOut`: keep what it writes on stdout (else it goes nowhere).
            bool Start(const std::vector<std::string>& args, const std::string& cwd, bool wantOut)
            {
                int out[2] = {-1, -1};
                int err[2] = {-1, -1};
                const int null = open("/dev/null", O_RDWR | O_CLOEXEC);
                if (null < 0 || PipeCloseOnExec(err) != 0 || (wantOut && PipeCloseOnExec(out) != 0))
                {
                    for (int fd : {null, out[0], out[1], err[0], err[1]})
                    {
                        if (fd >= 0)
                        {
                            close(fd);
                        }
                    }
                    return false;
                }
                // Everything the child needs is made before the fork: only
                // async-signal-safe calls may run between fork and exec.
                std::vector<char*> argv;
                for (const std::string& arg : args)
                {
                    argv.push_back(const_cast<char*>(arg.c_str()));
                }
                argv.push_back(nullptr);
                const int outSource = wantOut ? out[1] : null;
                m_pid = fork();
                if (m_pid == 0)
                {
                    setsid();
                    // Out of the way of 0..4 first, so no dup2 below overwrites a source.
                    const int keepNull = fcntl(null, F_DUPFD, FirstFreeFd);
                    const int keepOut = fcntl(outSource, F_DUPFD, FirstFreeFd);
                    const int keepErr = fcntl(err[1], F_DUPFD, FirstFreeFd);
                    dup2(keepNull, STDIN_FILENO);
                    dup2(keepNull, STDOUT_FILENO);
                    dup2(keepNull, STDERR_FILENO);
                    dup2(keepOut, ScriptOut);
                    dup2(keepErr, ScriptErr);
                    CloseFrom(ScriptErr + 1);
                    if (chdir(cwd.c_str()) != 0)
                    {
                        _exit(ExecFailedStatus);
                    }
                    execvp(argv[0], argv.data());
                    _exit(ExecFailedStatus);
                }
                close(null);
                close(err[1]);
                if (out[1] >= 0)
                {
                    close(out[1]);
                }
                m_err = err[0];
                m_out = out[0];
                if (m_pid < 0)
                {
                    return false;
                }
                for (int fd : {m_out, m_err})
                {
                    if (fd >= 0)
                    {
                        fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
                    }
                }
                return true;
            }

            int Out() const { return m_out; }
            int Err() const { return m_err; }

            // True when the worker has ended; `status` is its exit code.
            bool Reap(int& status)
            {
                if (m_pid <= 0 || m_reaped)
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

            // Asks the whole group to end, then kills what is left of it.
            void Stop()
            {
                int status = 0;
                if (Reap(status))
                {
                    return;
                }
                kill(-m_pid, SIGTERM);
                for (int waited = 0; waited < StopGraceMs; waited += ExitPollMs)
                {
                    if (Reap(status))
                    {
                        kill(-m_pid, SIGKILL);
                        return;
                    }
                    std::this_thread::sleep_for(std::chrono::milliseconds(ExitPollMs));
                }
                kill(-m_pid, SIGKILL);
                waitpid(m_pid, nullptr, 0);
                m_reaped = true;
                m_status = SignalExitBase + SIGKILL;
            }

        private:
            pid_t m_pid{-1};
            int m_out{-1};
            int m_err{-1};
            bool m_reaped{};
            int m_status{};
        };

        // Reads from the worker into `out` and `err` until it ends, `stop` is
        // set or `seconds` pass; then it is stopped (unless it ended by itself).
        Ending Drive(Worker& worker, int seconds, const std::function<bool()>& stop, const std::function<bool(std::string_view)>& out,
            const std::function<bool(std::string_view)>& err, int& status)
        {
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
            std::vector<char> buffer(ReadBytes);
            bool outOpen = worker.Out() >= 0;
            bool errOpen = worker.Err() >= 0;
            // False when the callback refused more.
            auto take = [&](int fd, bool& open, const std::function<bool(std::string_view)>& sink) {
                while (open)
                {
                    const ssize_t got = read(fd, buffer.data(), buffer.size());
                    if (got > 0)
                    {
                        if (!sink(std::string_view(buffer.data(), static_cast<size_t>(got))))
                        {
                            return false;
                        }
                        continue;
                    }
                    if (got < 0 && (errno == EAGAIN || errno == EINTR))
                    {
                        break;
                    }
                    open = false;
                }
                return true;
            };
            while (true)
            {
                if (stop())
                {
                    worker.Stop();
                    return Ending::Stopped;
                }
                if (std::chrono::steady_clock::now() >= deadline)
                {
                    worker.Stop();
                    return Ending::TimedOut;
                }
                pollfd waits[2] = {{outOpen ? worker.Out() : -1, POLLIN, 0}, {errOpen ? worker.Err() : -1, POLLIN, 0}};
                poll(waits, 2, PollMs);
                if (!take(worker.Out(), outOpen, out) || !take(worker.Err(), errOpen, err))
                {
                    worker.Stop();
                    return Ending::Refused;
                }
                if (worker.Reap(status))
                {
                    // Something it started may hold the pipes open: what is there now is all that is waited for.
                    for (int waited = 0; waited < DrainMs && (outOpen || errOpen); waited += PollMs)
                    {
                        pollfd rest[2] = {{outOpen ? worker.Out() : -1, POLLIN, 0}, {errOpen ? worker.Err() : -1, POLLIN, 0}};
                        if (poll(rest, 2, PollMs) <= 0)
                        {
                            break;
                        }
                        if (!take(worker.Out(), outOpen, out) || !take(worker.Err(), errOpen, err))
                        {
                            return Ending::Refused;
                        }
                    }
                    return Ending::Exited;
                }
            }
        }

#else
        class Worker
        {
        public:
            ~Worker() { Stop(); }

            bool Start(const std::vector<std::string>& args, const std::string& cwd, bool wantOut)
            {
                SECURITY_ATTRIBUTES inherit{};
                inherit.nLength = sizeof(inherit);
                inherit.bInheritHandle = TRUE;
                HANDLE outWrite = nullptr;
                HANDLE errWrite = nullptr;
                if (wantOut && !CreatePipe(&m_out, &outWrite, &inherit, 0))
                {
                    return false;
                }
                if (!CreatePipe(&m_err, &errWrite, &inherit, 0))
                {
                    return false;
                }
                const HANDLE nul = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit, OPEN_EXISTING, 0, nullptr);
                STARTUPINFOW startup{};
                startup.cb = sizeof(startup);
                startup.dwFlags = STARTF_USESTDHANDLES;
                startup.hStdInput = nul;
                startup.hStdOutput = wantOut ? outWrite : nul;
                startup.hStdError = errWrite;
                std::wstring command = CommandLine(args);
                const std::wstring directory = Widen(cwd);
                PROCESS_INFORMATION process{};
                const BOOL started = CreateProcessW(nullptr, command.data(), nullptr, nullptr, TRUE, CREATE_NEW_PROCESS_GROUP | CREATE_NO_WINDOW, nullptr,
                    directory.c_str(), &startup, &process);
                if (nul != INVALID_HANDLE_VALUE)
                {
                    CloseHandle(nul);
                }
                if (outWrite != nullptr)
                {
                    CloseHandle(outWrite);
                }
                if (errWrite != nullptr)
                {
                    CloseHandle(errWrite);
                }
                if (!started)
                {
                    return false;
                }
                m_process = process.hProcess;
                m_pid = process.dwProcessId;
                CloseHandle(process.hThread);
                return true;
            }

            int Out() const { return m_out != nullptr ? 1 : -1; }
            int Err() const { return m_err != nullptr ? 1 : -1; }

            int Pull(bool err, char* buffer, size_t length)
            {
                HANDLE handle = err ? m_err : m_out;
                if (handle == nullptr)
                {
                    return 0;
                }
                DWORD available = 0;
                if (!PeekNamedPipe(handle, nullptr, 0, nullptr, &available, nullptr))
                {
                    return 0;
                }
                if (available == 0)
                {
                    return -1;
                }
                DWORD got = 0;
                if (!ReadFile(handle, buffer, static_cast<DWORD>(std::min(length, static_cast<size_t>(available))), &got, nullptr) || got == 0)
                {
                    return 0;
                }
                return static_cast<int>(got);
            }

            bool Reap(int& status)
            {
                if (m_pid == 0 || m_reaped)
                {
                    status = m_status;
                    return true;
                }
                if (WaitForSingleObject(m_process, 0) != WAIT_OBJECT_0)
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

            void Stop()
            {
                int status = 0;
                if (Reap(status) || m_pid == 0)
                {
                    return;
                }
                KillProcessTree(m_pid);
                if (m_process != nullptr)
                {
                    WaitForSingleObject(m_process, StopGraceMs);
                    CloseHandle(m_process);
                    m_process = nullptr;
                }
                m_reaped = true;
                m_status = SignalExitBase + 9;
            }

        private:
            HANDLE m_out{nullptr};
            HANDLE m_err{nullptr};
            HANDLE m_process{nullptr};
            DWORD m_pid{};
            bool m_reaped{};
            int m_status{};
        };

        Ending Drive(Worker& worker, int seconds, const std::function<bool()>& stop, const std::function<bool(std::string_view)>& out,
            const std::function<bool(std::string_view)>& err, int& status)
        {
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
            std::vector<char> buffer(ReadBytes);
            bool outOpen = worker.Out() >= 0;
            bool errOpen = worker.Err() >= 0;
            auto take = [&](bool isErr, bool& open, const std::function<bool(std::string_view)>& sink) {
                while (open)
                {
                    const int got = worker.Pull(isErr, buffer.data(), buffer.size());
                    if (got > 0)
                    {
                        if (!sink(std::string_view(buffer.data(), static_cast<size_t>(got))))
                        {
                            return false;
                        }
                        continue;
                    }
                    if (got < 0)
                    {
                        break;
                    }
                    open = false;
                }
                return true;
            };
            while (true)
            {
                if (stop())
                {
                    worker.Stop();
                    return Ending::Stopped;
                }
                if (std::chrono::steady_clock::now() >= deadline)
                {
                    worker.Stop();
                    return Ending::TimedOut;
                }
                Sleep(PollMs);
                if (!take(false, outOpen, out) || !take(true, errOpen, err))
                {
                    worker.Stop();
                    return Ending::Refused;
                }
                if (worker.Reap(status))
                {
                    take(false, outOpen, out);
                    take(true, errOpen, err);
                    return Ending::Exited;
                }
            }
        }
#endif

        std::string Shell()
        {
            return ChooseShell(g_getenv("SHELL"));
        }

        // A job's folder, `<root>/<random>/` with spec.json, inputs/ and out/; gone with it.
        class JobFolder
        {
        public:
            ~JobFolder() { Remove(); }

            // Removes it now (before telling the caller the job is done), not at the end of scope.
            void Remove()
            {
                if (!m_path.empty())
                {
                    RemoveTree(m_path);
                    m_path.clear();
                }
            }

            bool Make(const std::string& root, const std::string& spec)
            {
                if (root.empty() || g_mkdir_with_parents(root.c_str(), FolderMode) != 0)
                {
                    return false;
                }
                std::string path = root + "/" + JobTemplate;
                if (g_mkdtemp_full(path.data(), FolderMode) == nullptr)
                {
                    return false;
                }
                m_path = path;
                const std::string specPath = m_path + "/" + SpecFile;
                if (g_mkdir(Inputs().c_str(), FolderMode) != 0 || g_mkdir(Out().c_str(), FolderMode) != 0 ||
                    !g_file_set_contents(specPath.c_str(), spec.data(), static_cast<gssize>(spec.size()), nullptr))
                {
                    return false;
                }
                g_chmod(specPath.c_str(), FileMode);
                return true;
            }

            const std::string& Path() const { return m_path; }
            std::string Inputs() const { return m_path + "/" + InputsFolder; }
            std::string Out() const { return m_path + "/" + OutFolder; }

        private:
            std::string m_path;
        };

        bool Fail(Channel& channel, const std::string& why)
        {
            GenFrame frame;
            frame.kind = GenFrame::Kind::Fail;
            frame.text = why;
            return channel.WriteFrame(EncodeGenFrame(frame));
        }

        // Reads what the caller sends while the worker runs: CANCEL, or nothing.
        // Either way, `stop` then tells the worker to end.
        void Listen(Channel& channel, std::atomic<bool>& cancel, std::atomic<bool>& gone, std::atomic<bool>& stop)
        {
            Fields fields;
            while (!gone && channel.ReadFrame(fields))
            {
                const std::optional<GenFrame> frame = ParseGenFrame(fields);
                if (!frame || frame->kind != GenFrame::Kind::Cancel)
                {
                    break;
                }
                cancel = true;
                stop = true;
            }
            gone = true;
            stop = true;
        }

        // Keeps an attached job's slots taken for as long as it runs; the line of detached ones goes on after.
        class AttachedScope
        {
        public:
            AttachedScope(GenJobs& jobs, std::string key)
                : m_jobs{jobs}
                , m_key{std::move(key)}
            {
            }
            ~AttachedScope() { m_jobs.EndAttached(m_key); }
            AttachedScope(const AttachedScope&) = delete;
            AttachedScope& operator=(const AttachedScope&) = delete;

        private:
            GenJobs& m_jobs;
            std::string m_key;
        };
    }

    std::optional<std::string> RunGenVerb(const std::string& command, const std::string& verb, int seconds, size_t maxBytes, std::string& why,
        const std::function<bool()>& stop, const std::vector<std::pair<std::string, std::string>>& environment)
    {
        Worker worker;
        if (!worker.Start(GenWorkerArgv(Shell(), GenWorkerScript(command, verb, "", environment)), g_get_home_dir(), true))
        {
            why = CannotStart;
            return std::nullopt;
        }
        std::string answer;
        std::string lastLine;
        LineSplitter lines;
        int status = 0;
        const Ending ending = Drive(
            worker, seconds, [&] { return stop && stop(); },
            [&](std::string_view bytes) {
                answer.append(bytes);
                return answer.size() <= maxBytes;
            },
            [&](std::string_view bytes) {
                lines.Feed(bytes, [&](std::string line) { lastLine = std::move(line); });
                return true;
            },
            status);
        lines.Flush([&](std::string line) { lastLine = std::move(line); });
        while (!answer.empty() && g_ascii_isspace(answer.back()))
        {
            answer.pop_back();
        }
        if (ending != Ending::Exited || status != 0 || answer.empty())
        {
            why.clear();
            if (ending == Ending::TimedOut)
            {
                why += " in time";
            }
            else if (ending == Ending::Refused)
            {
                why += " (its answer is too long)";
            }
            else if (!lastLine.empty())
            {
                why += ": " + SanitizeText(lastLine, MaxGenReasonBytes);
            }
            return std::nullopt;
        }
        return answer;
    }

    std::optional<int> RunGenCommand(const std::string& command, int seconds, size_t maxBytes, std::string& output, std::string& why)
    {
        output.clear();
        why.clear();
        // In a group of its own, so an `exit` in it ends only it (not the login shell, which would say "logout").
#ifdef _WIN32
        const std::string grouped = "& {\n" + command + "\n}";
#else
        const std::string grouped = "(\n" + command + "\n)";
#endif
        Worker worker;
        if (!worker.Start(GenWorkerArgv(Shell(), GenWorkerScript(grouped, "", "")), g_get_home_dir(), true))
        {
            why = "Cannot start it on that computer.";
            return std::nullopt;
        }
        // Both streams, keeping the end.
        auto keep = [&](std::string_view bytes) {
            output.append(bytes);
            if (output.size() > maxBytes)
            {
                output.erase(0, output.size() - maxBytes);
            }
            return true;
        };
        int status = 0;
        const Ending ending = Drive(worker, seconds, [] { return false; }, keep, keep, status);
        while (!output.empty() && g_ascii_isspace(output.back()))
        {
            output.pop_back();
        }
        if (ending != Ending::Exited)
        {
            why = "It did not end within " + std::to_string(seconds) + " s, so it was stopped.";
            return std::nullopt;
        }
        return status;
    }

    BulkNext GenStopServiceHandler::Handle(BulkSession& session, const Fields& request)
    {
        Channel& channel = session.channel;
        const std::optional<std::string> name = ParseGenStopServiceRequest(request);
        if (!name)
        {
            return channel.WriteFrame({"ERR", "bad request"}) ? BulkNext::Continue : BulkNext::End;
        }
        const std::optional<GenServiceRecord> service = session.services.jobs.FindService(*name);
        if (!service)
        {
            return channel.WriteFrame({"ERR", "That computer keeps no service called " + *name + " (gibson-gen status lists them)."}) ? BulkNext::Continue
                                                                                                                                 : BulkNext::End;
        }
        if (service->service.stop.empty())
        {
            return channel.WriteFrame({"ERR", "Service " + *name + " was declared without a stop command (stop=...), so it cannot be stopped from here."})
                       ? BulkNext::Continue
                       : BulkNext::End;
        }
        const std::string who = session.services.book.NameOf(session.peer);
        std::cout << "gen: stopping service " << *name << " for " << who << ": " << service->service.stop << std::endl;
        // Its stop command may take a while (a server saving its state); the keepalive ends dead links.
        channel.SetIdleForever();
        std::string output;
        std::string why;
        const std::optional<int> code = RunGenCommand(service->service.stop, GenStopTimeoutSeconds, MaxGenReasonBytes, output, why);
        if (!code)
        {
            std::cout << "gen: stopping service " << *name << ": " << why << std::endl;
            return channel.WriteFrame({"ERR", why}) ? BulkNext::Continue : BulkNext::End;
        }
        std::cout << "gen: stopping service " << *name << ": exit " << *code << (output.empty() ? std::string() : ": " + SanitizeText(output, MaxGenStatusLineBytes))
                  << std::endl;
        // It stays listed until its port stops answering (GenJobs::Watch).
        return channel.WriteFrame({"OK", std::to_string(*code), HexEncode(output)}) ? BulkNext::Continue : BulkNext::End;
    }

    std::optional<std::vector<std::string>> GenJobNeeds(const GenRequest& request, const GenLimits& limits, std::string& error)
    {
        const std::optional<std::vector<std::string>> inSpec = GenSpecNeeds(request.spec, error);
        if (!inSpec)
        {
            return std::nullopt;
        }
        const std::optional<std::vector<std::string>> requiredInSpec = GenSpecRequires(request.spec, error);
        if (!requiredInSpec)
        {
            return std::nullopt;
        }
        const std::vector<std::string> required = MergeGenNeeds(request.required, *requiredInSpec);
        if (required.size() > MaxGenRequires)
        {
            error = "A job may require " + std::to_string(MaxGenRequires) + " capabilities at most.";
            return std::nullopt;
        }
        error = GenRequiresRefusal(limits.capabilities, required);
        if (!error.empty())
        {
            return std::nullopt;
        }
        const std::vector<std::string> needs = GenNeedsOrDefault(MergeGenNeeds(request.needs, *inSpec));
        if (needs.size() > MaxGenNeeds)
        {
            error = "A job may need " + std::to_string(MaxGenNeeds) + " resources at most.";
            return std::nullopt;
        }
        error = GenNeedsRefusal(limits, needs);
        if (!error.empty())
        {
            return std::nullopt;
        }
        return needs;
    }

    BulkNext GenCapsHandler::Handle(BulkSession& session, const Fields&)
    {
        // Whether jobs are on, and a worker set up, is the plugin's gate (GenPlugin).
        Channel& channel = session.channel;
        std::string why;
        const std::optional<std::string> caps = RunGenVerb(session.services.gen.command, "caps", GenCapsTimeoutSeconds, MaxGenCapsBytes, why, {},
            GenCommandEnvironment(session.services.gen));
        if (!caps)
        {
            const std::string reason = why == CannotStart ? why : "The generator on that computer could not say what it can do" + why + ".";
            return channel.WriteFrame({"ERR", reason}) ? BulkNext::Continue : BulkNext::End;
        }
        // With what is taken and free here now, so a caller can pick a computer.
        const std::string answer = GenCapsWithSlots(*caps, session.services.jobs.SlotsJson());
        return channel.WriteFrame(EncodeGenCapsReply(answer)) ? BulkNext::Continue : BulkNext::End;
    }

    // What the jobs here are doing (or the last one did), for any paired computer.
    BulkNext GenStatusHandler::Handle(BulkSession& session, const Fields&)
    {
        const GenSettings& settings = session.services.gen;
        GenStatusView view;
        for (auto& [key, job] : settings.board->Running())
        {
            view.names.push_back(job.peer.empty() ? std::string() : session.services.book.NameOf(job.peer));
            view.running.push_back(std::move(job));
        }
        view.last = settings.board->Last();
        view.queued = session.services.jobs.Queued();
        view.slotsJson = session.services.jobs.SlotsJson();
        view.limit = settings.limits.jobs;
        if (view.limit > 1 || !settings.limits.resources.empty())
        {
            view.slotsText = session.services.jobs.SlotsText();
        }
        const double now = Now();
        view.servicesText = GenServicesText(session.services.jobs.Services(), now, settings.llmPort);
        session.channel.WriteFrame(EncodeGenStatusReply({GenStatusJson(view, now), GenStatusText(view, now)}));
        return BulkNext::Continue;
    }

    BulkNext GenHandler::Handle(BulkSession& session, const Fields& request)
    {
        Channel& channel = session.channel;
        // Whether jobs are on, and a worker set up, is the plugin's gate (GenPlugin).
        const GenSettings& settings = session.services.gen;
        std::string error;
        const std::optional<GenRequest> parsed = ParseGenRequest(request, error);
        if (!parsed)
        {
            channel.WriteFrame({"ERR", error});
            return BulkNext::Continue;
        }
        // With what this computer offers now.
        const std::optional<std::vector<std::string>> needs = GenJobNeeds(*parsed, session.services.jobs.Limits(), error);
        if (!needs)
        {
            channel.WriteFrame({"ERR", error});
            return BulkNext::Continue;
        }
        // Only when there is room for it now, with detached ones waiting first (an attached job does not wait).
        GenSlotMap slots;
        const std::optional<std::string> key = session.services.jobs.BeginAttached(*needs, slots);
        if (!key)
        {
            channel.WriteFrame({"ERR", Busy});
            return BulkNext::Continue;
        }
        AttachedScope busy(session.services.jobs, *key);
        const GenJobRef ref{*key, session.peer, parsed->label, *needs};
        std::shared_ptr<GenJobState> state;
        JobFolder job;
        if (!job.Make(settings.folder, parsed->spec))
        {
            channel.WriteFrame({"ERR", NoFolder});
            return BulkNext::Continue;
        }
        if (!channel.WriteFrame({"OK"}))
        {
            return BulkNext::End;
        }
        auto ended = [&](const std::string& outcome) {
            settings.board->End(*key, outcome, Now());
            if (settings.ended)
            {
                settings.ended(ref, outcome);
            }
        };
        std::string why;
        if (!ReceiveGenInputs(channel, job.Inputs(), parsed->inputs, why))
        {
            if (!why.empty())
            {
                Fail(channel, why);
            }
            ended(why.empty() ? "connection lost" : why);
            return BulkNext::End;
        }

        // The inputs came in under the usual idle timeout; the worker may be quiet
        // for a long time, and the keepalive ends dead links.
        channel.SetIdleForever();
        Worker worker;
        std::vector<std::pair<std::string, std::string>> environment = GenSlotsEnvironment(settings.limits, slots);
        for (auto& variable : GenCommandEnvironment(settings))
        {
            environment.push_back(std::move(variable));
        }
        const std::string script = GenWorkerScript(settings.command, "run", job.Path(), environment);
        // In a scope of its own, and measured: a job that runs away with the memory
        // is killed alone, and says so (JobScope.h).
        const std::vector<std::string> argv = ScopedArgv(OomWatchedArgv(GenWorkerArgv(Shell(), script)), JobScopeUnit(*key), settings.scope);
        if (!worker.Start(argv, job.Path(), false))
        {
            Fail(channel, CannotStart);
            ended(CannotStart);
            return BulkNext::End;
        }
        const double startedAt = Now();
        state = settings.board->Begin(*key, session.peer, parsed->label, startedAt, {}, *needs);
        if (settings.started)
        {
            settings.started(ref, startedAt);
        }

        std::atomic<bool> cancel{false};
        std::atomic<bool> gone{false};
        // A CANCEL, or the caller going away: either way the worker is stopped.
        std::atomic<bool> stop{false};
        std::thread listener([&] { Listen(channel, cancel, gone, stop); });
        LineSplitter lines;
        std::optional<JobOomReport> oom;
        auto forward = [&](std::string line) {
            if (const std::optional<JobOomReport> killed = ParseJobOomLine(line))
            {
                // The watch shell's report: the caller reads it in words.
                oom = killed;
                line = "gibson: " + DescribeJobOom(*killed);
            }
            else if (const std::optional<std::string> named = ParseGenWorkerLine(line))
            {
                // Which worker has it: for the figures, not the caller's log.
                state->Line(line);
                if (settings.workerNamed)
                {
                    settings.workerNamed(ref, *named);
                }
                return;
            }
            if (const std::optional<GenProgress> progress = state->Line(line); progress && settings.progressed)
            {
                settings.progressed(ref, *progress);
            }
            // A service it leaves running (GenServices.h); passed on as any line, so the caller sees it too.
            std::string bad;
            if (const std::optional<GenServiceDeclaration> service = ParseGenServiceLine(line, bad))
            {
                session.services.jobs.DeclareService(*key, *service, session.peer, parsed->label);
            }
            else if (!bad.empty())
            {
                std::cout << "gen: " << parsed->label << ": " << bad << std::endl;
            }
            GenFrame frame;
            frame.kind = GenFrame::Kind::Log;
            frame.text = std::move(line);
            if (!channel.WriteFrame(EncodeGenFrame(frame)))
            {
                gone = true;
            }
        };
        int status = 0;
        const Ending ending = Drive(
            worker, settings.timeoutSeconds, [&] { return stop || state->StopRequested(); }, [](std::string_view) { return true; },
            [&](std::string_view bytes) {
                lines.Feed(bytes, forward);
                return !gone;
            },
            status);
        lines.Flush(forward);

        std::string outcome;
        if (gone)
        {
            outcome = "connection lost";
        }
        else if (ending == Ending::Stopped && !cancel && state->StopRequested())
        {
            outcome = StoppedHere;
            Fail(channel, StoppedHere);
        }
        else if (ending == Ending::Stopped || cancel)
        {
            outcome = Cancelled;
            Fail(channel, Cancelled);
        }
        else if (ending == Ending::TimedOut)
        {
            outcome = "Stopped after " + std::to_string(settings.timeoutSeconds) + " seconds (gen-timeout).";
            Fail(channel, outcome);
        }
        else
        {
            // Every file in out/ goes back, whatever the exit code: a failed
            // worker may have left a result.json that says why.
            std::vector<GenOutput> outputs;
            if (!ListGenOutputs(job.Out(), outputs, error))
            {
                outcome = error;
                Fail(channel, error);
            }
            else
            {
                bool sent = true;
                for (const GenOutput& output : outputs)
                {
                    if (cancel || gone || !SendGenFile(channel, job.Out() + "/" + output.name, output.name, output.size))
                    {
                        sent = false;
                        break;
                    }
                }
                if (sent)
                {
                    // Gone before DONE: a caller that has DONE knows the job left nothing behind.
                    job.Remove();
                    GenFrame done;
                    done.kind = GenFrame::Kind::Done;
                    done.exitCode = status;
                    channel.WriteFrame(EncodeGenFrame(done));
                    outcome = "exit " + std::to_string(status) + (oom ? ": " + DescribeJobOom(*oom) : std::string());
                }
                else if (cancel && !gone)
                {
                    outcome = Cancelled;
                    Fail(channel, Cancelled);
                }
                else
                {
                    outcome = "connection lost";
                }
            }
        }
        gone = true;
        channel.Close();
        listener.join();
        worker.Stop();
        ended(outcome);
        return BulkNext::End;
    }
}
