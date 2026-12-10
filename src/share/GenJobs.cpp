#include "GenJobs.h"

#include "CommandLaunch.h"
#include "ShareClock.h"

#include <fcntl.h>
#include <sys/stat.h>
#ifdef _WIN32
#include "WinPort.h"
#include <windows.h>
#else
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include "PosixPort.h"
#endif
#ifdef __APPLE__
#include <libproc.h>
#include <sys/sysctl.h>
#endif

#include <glib.h>
#include <glib/gstdio.h>

#include <algorithm>
#include <cerrno>
#include <climits>
#include <cstdlib>
#include <iostream>

namespace Gibson
{
    namespace
    {
        constexpr int PollMs = 200;
        // A worker gets longer to stop than an attached one: it may save a checkpoint on TERM.
        constexpr int StopGraceMs = 5000;
        // How long GENCANCEL waits for a running job to be over before it answers.
        constexpr int CancelWaitMs = StopGraceMs + 3000;
        constexpr int FolderMode = 0700;
        constexpr int FileMode = 0600;
        constexpr int ExecFailedStatus = 127;
        constexpr int FirstFreeFd = 10;
        constexpr int NewIdTries = 16;
        constexpr size_t ReadBytes = 16 * 1024;
        constexpr size_t MaxSmallFileBytes = 4096;

        constexpr const char* RecordFile = "job.json";
        constexpr const char* SpecFile = "spec.json";
        constexpr const char* InputsName = "inputs";
        constexpr const char* OutName = "out";
        constexpr const char* LogFile = "log";
        constexpr const char* PidFile = "pid";
        constexpr const char* StatusFile = "status";
        constexpr const char* CancelledFile = "cancelled";
        constexpr const char* TimedOutFile = "timed-out";

        constexpr const char* CannotStart = "Cannot start the generator on that computer.";
        constexpr const char* StoppedHere = "Stopped by that computer's user.";
        constexpr const char* NoSuchJob = "No such job on that computer.";

        std::string Shell()
        {
            return ChooseShell(g_getenv("SHELL"));
        }

        // A small file's contents, without the trailing whitespace; nullopt when it cannot be read.
        std::optional<std::string> ReadSmall(const std::string& path)
        {
            g_autofree char* contents = nullptr;
            gsize length = 0;
            if (!g_file_get_contents(path.c_str(), &contents, &length, nullptr) || length > MaxSmallFileBytes)
            {
                return std::nullopt;
            }
            std::string text(contents, length);
            while (!text.empty() && g_ascii_isspace(text.back()))
            {
                text.pop_back();
            }
            return text;
        }

        std::optional<int> ReadNumber(const std::string& path)
        {
            const std::optional<std::string> text = ReadSmall(path);
            if (!text || text->empty() || text->size() > 10 || !std::all_of(text->begin(), text->end(), [](char c) { return c >= '0' && c <= '9'; }))
            {
                return std::nullopt;
            }
            return std::atoi(text->c_str());
        }

        bool Exists(const std::string& path)
        {
            struct stat info{};
            return lstat(path.c_str(), &info) == 0;
        }

        const std::string& BootId()
        {
#ifdef _WIN32
            static const std::string boot = [] {
                FILETIME now{};
                GetSystemTimeAsFileTime(&now);
                ULARGE_INTEGER value{};
                value.LowPart = now.dwLowDateTime;
                value.HighPart = now.dwHighDateTime;
                const unsigned long long ticks = value.QuadPart - static_cast<unsigned long long>(GetTickCount64()) * 10000ull;
                return std::to_string(ticks);
            }();
#elif defined(__APPLE__)
            // macOS has no boot_id: the kernel's id for this boot session.
            static const std::string boot = [] {
                char uuid[64] = {};
                size_t length = sizeof(uuid) - 1;
                return sysctlbyname("kern.bootsessionuuid", uuid, &length, nullptr, 0) == 0 ? std::string(uuid) : std::string();
            }();
#else
            static const std::string boot = ReadSmall("/proc/sys/kernel/random/boot_id").value_or("");
#endif
            return boot;
        }

        std::optional<ProcStat> StatOf(int pid)
        {
#ifdef _WIN32
            const HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(pid));
            if (process == nullptr)
            {
                return std::nullopt;
            }
            DWORD code = 0;
            GetExitCodeProcess(process, &code);
            FILETIME created{};
            FILETIME exited{};
            FILETIME kernel{};
            FILETIME user{};
            const BOOL times = GetProcessTimes(process, &created, &exited, &kernel, &user);
            CloseHandle(process);
            if (!times)
            {
                return std::nullopt;
            }
            ULARGE_INTEGER start{};
            start.LowPart = created.dwLowDateTime;
            start.HighPart = created.dwHighDateTime;
            ProcStat stat;
            stat.state = code == STILL_ACTIVE ? 'R' : 'Z';
            stat.start = start.QuadPart;
            return stat;
#elif defined(__APPLE__)
            // No /proc: the kernel's process record, its state and start time (in microseconds).
            kinfo_proc info{};
            size_t length = sizeof(info);
            int query[] = {CTL_KERN, KERN_PROC, KERN_PROC_PID, pid};
            if (sysctl(query, 4, &info, &length, nullptr, 0) != 0 || length == 0)
            {
                return std::nullopt;
            }
            ProcStat stat;
            stat.state = info.kp_proc.p_stat == SZOMB ? 'Z' : 'R';
            const timeval started = info.kp_proc.p_starttime;
            stat.start = static_cast<uint64_t>(started.tv_sec) * 1000000ull + static_cast<uint64_t>(started.tv_usec);
            return stat;
#else
            const std::optional<std::string> text = ReadSmall("/proc/" + std::to_string(pid) + "/stat");
            return text ? ParseProcStat(*text) : std::nullopt;
#endif
        }

        // The supervisor's pid: as recorded, or as it wrote it itself (Gibson
        // stopped between starting it and recording it).
        int SupervisorPid(const GenJobRecord& job, const std::string& folder)
        {
            return job.pid > 1 ? job.pid : ReadNumber(folder + "/" + PidFile).value_or(0);
        }

        // Whether the job's supervisor still runs: the pid lives, on this boot, and
        // is the process that was started (its start time, or else its working folder).
        bool SupervisorAlive(const GenJobRecord& job, const std::string& folder)
        {
            const int pid = SupervisorPid(job, folder);
            if (pid <= 1 || (!job.boot.empty() && job.boot != BootId()))
            {
                return false;
            }
            const std::optional<ProcStat> stat = StatOf(pid);
            if (!stat || stat->state == 'Z' || stat->state == 'X')
            {
                return false;
            }
            if (job.pidStart != 0)
            {
                return stat->start == job.pidStart;
            }
#ifdef _WIN32
            return true;
#elif defined(__APPLE__)
            proc_vnodepathinfo where{};
            g_autofree char* canonical = realpath(folder.c_str(), nullptr);
            return proc_pidinfo(pid, PROC_PIDVNODEPATHINFO, 0, &where, sizeof(where)) == sizeof(where) && canonical != nullptr &&
                   std::string(where.pvi_cdir.vip_path) == canonical;
#else
            char where[PATH_MAX];
            const std::string link = "/proc/" + std::to_string(pid) + "/cwd";
            const ssize_t length = readlink(link.c_str(), where, sizeof(where) - 1);
            g_autofree char* canonical = realpath(folder.c_str(), nullptr);
            return length > 0 && canonical != nullptr && std::string(where, static_cast<size_t>(length)) == canonical;
#endif
        }

        GenJobTrace TraceOf(const std::string& folder)
        {
            GenJobTrace trace;
            const std::optional<std::string> reason = ReadSmall(folder + "/" + CancelledFile);
            trace.cancelled = reason.has_value() || Exists(folder + "/" + CancelledFile);
            trace.cancelReason = reason.value_or("");
            trace.timedOut = Exists(folder + "/" + TimedOutFile);
            trace.status = ReadNumber(folder + "/" + StatusFile);
            return trace;
        }

        bool WriteFile(const std::string& path, const std::string& contents)
        {
            if (!g_file_set_contents(path.c_str(), contents.data(), static_cast<gssize>(contents.size()), nullptr))
            {
                return false;
            }
            g_chmod(path.c_str(), FileMode);
            return true;
        }

        // Starts `args` in `cwd` as a grandchild that init (or the user's
        // subreaper) adopts, in a session and process group of its own, with
        // /dev/null for its standard streams and nothing else open: Gibson can
        // go away and it runs on. Its pid, or -1.
        pid_t SpawnDetached(const std::vector<std::string>& args, const std::string& cwd)
        {
#ifdef _WIN32
            if (args.empty())
            {
                return -1;
            }
            std::wstring command = CommandLine(args);
            SECURITY_ATTRIBUTES inherit{};
            inherit.nLength = sizeof(inherit);
            inherit.bInheritHandle = TRUE;
            const HANDLE nul = CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit, OPEN_EXISTING, 0, nullptr);
            STARTUPINFOW startup{};
            startup.cb = sizeof(startup);
            startup.dwFlags = STARTF_USESTDHANDLES;
            startup.hStdInput = nul;
            startup.hStdOutput = nul;
            startup.hStdError = nul;
            const std::wstring directory = Widen(cwd);
            PROCESS_INFORMATION process{};
            const DWORD flags = CREATE_NEW_PROCESS_GROUP | DETACHED_PROCESS | CREATE_BREAKAWAY_FROM_JOB | CREATE_NO_WINDOW;
            BOOL started = CreateProcessW(nullptr, command.data(), nullptr, nullptr, TRUE, flags, nullptr, directory.c_str(), &startup, &process);
            if (!started)
            {
                started = CreateProcessW(nullptr, command.data(), nullptr, nullptr, TRUE, flags & ~CREATE_BREAKAWAY_FROM_JOB, nullptr, directory.c_str(), &startup, &process);
            }
            if (nul != INVALID_HANDLE_VALUE)
            {
                CloseHandle(nul);
            }
            if (!started)
            {
                return -1;
            }
            const pid_t pid = static_cast<pid_t>(process.dwProcessId);
            CloseHandle(process.hThread);
            CloseHandle(process.hProcess);
            return pid;
#else
            // Everything the children need is made before the fork: only
            // async-signal-safe calls may run between fork and exec.
            std::vector<char*> argv;
            for (const std::string& arg : args)
            {
                argv.push_back(const_cast<char*>(arg.c_str()));
            }
            argv.push_back(nullptr);
            int report[2] = {-1, -1};
            const int null = open("/dev/null", O_RDWR | O_CLOEXEC);
            if (null < 0 || PipeCloseOnExec(report) != 0)
            {
                for (int fd : {null, report[0], report[1]})
                {
                    if (fd >= 0)
                    {
                        close(fd);
                    }
                }
                return -1;
            }
            const pid_t middle = fork();
            if (middle == 0)
            {
                const pid_t pid = fork();
                if (pid == 0)
                {
                    setsid();
                    // What Gibson's threads blocked or ignored is not the job's business.
                    sigset_t none;
                    sigemptyset(&none);
                    sigprocmask(SIG_SETMASK, &none, nullptr);
                    for (int sig : {SIGPIPE, SIGINT, SIGTERM, SIGHUP, SIGQUIT, SIGCHLD})
                    {
                        signal(sig, SIG_DFL);
                    }
                    const int keepNull = fcntl(null, F_DUPFD, FirstFreeFd);
                    dup2(keepNull, STDIN_FILENO);
                    dup2(keepNull, STDOUT_FILENO);
                    dup2(keepNull, STDERR_FILENO);
                    CloseFrom(STDERR_FILENO + 1);
                    if (chdir(cwd.c_str()) != 0)
                    {
                        _exit(ExecFailedStatus);
                    }
                    execv(argv[0], argv.data());
                    _exit(ExecFailedStatus);
                }
                const ssize_t put = write(report[1], &pid, sizeof(pid));
                _exit(put == static_cast<ssize_t>(sizeof(pid)) && pid > 0 ? 0 : 1);
            }
            close(null);
            close(report[1]);
            pid_t pid = -1;
            if (middle > 0)
            {
                ssize_t got = 0;
                do
                {
                    got = read(report[0], &pid, sizeof(pid));
                } while (got < 0 && errno == EINTR);
                if (got != static_cast<ssize_t>(sizeof(pid)))
                {
                    pid = -1;
                }
                while (waitpid(middle, nullptr, 0) < 0 && errno == EINTR)
                {
                }
            }
            close(report[0]);
            return pid;
#endif
        }

        // What a job an older Gibson took in is taken to need: it said nothing,
        // so every resource with a limit (it runs alone, as it would have there).
        std::vector<std::string> OlderJobNeeds(const GenLimits& limits)
        {
            std::vector<std::string> needs;
            for (const auto& [resource, limit] : limits.resources)
            {
                if (limit > 0)
                {
                    needs.push_back(resource);
                }
            }
            return GenNeedsOrDefault(needs);
        }

        // Whether `slots` holds exactly one slot of each of `needs`.
        bool SlotsMatch(const GenSlotMap& slots, const std::vector<std::string>& needs)
        {
            if (slots.size() != needs.size())
            {
                return false;
            }
            return std::all_of(needs.begin(), needs.end(), [&](const std::string& need) { return slots.count(need) > 0; });
        }

        int PhaseRank(GenJobPhase phase)
        {
            if (phase == GenJobPhase::Running)
            {
                return 0;
            }
            return phase == GenJobPhase::Queued ? 1 : 2;
        }
    }

    GenJobs::GenJobs(const GenSettings& settings, std::string folder)
        : m_settings{settings}
        , m_folder{std::move(folder)}
    {
    }

    GenJobs::~GenJobs()
    {
        Stop();
    }

    void GenJobs::Start()
    {
        if (m_folder.empty() || m_thread.joinable())
        {
            return;
        }
        Scan();
        TellQueue();
        m_thread = std::thread([this] { Run(); });
    }

    void GenJobs::Stop()
    {
        {
            std::lock_guard lock(m_mutex);
            m_stop = true;
        }
        m_changed.notify_all();
        if (m_thread.joinable())
        {
            m_thread.join();
        }
    }

    void GenJobs::Scan()
    {
        if (g_mkdir_with_parents(m_folder.c_str(), FolderMode) != 0)
        {
            std::cerr << "gen: cannot make " << m_folder << std::endl;
            return;
        }
        g_autoptr(GDir) dir = g_dir_open(m_folder.c_str(), 0, nullptr);
        if (dir == nullptr)
        {
            return;
        }
        std::lock_guard lock(m_mutex);
        while (const char* name = g_dir_read_name(dir))
        {
            const std::string folder = m_folder + "/" + name;
            if (!ValidGenJobId(name))
            {
                continue;
            }
            const std::optional<std::string> text = [&]() -> std::optional<std::string> {
                g_autofree char* contents = nullptr;
                gsize length = 0;
                if (!g_file_get_contents((folder + "/" + RecordFile).c_str(), &contents, &length, nullptr))
                {
                    return std::nullopt;
                }
                return std::string(contents, length);
            }();
            std::optional<GenJobRecord> record = text ? ParseGenJobRecord(*text) : std::nullopt;
            if (!record || record->id != name)
            {
                std::cerr << "gen: " << folder << " is not a job this Gibson can read; left alone" << std::endl;
                continue;
            }
            // Its inputs never all came: Gibson went away while they did.
            if (record->phase == GenJobPhase::Receiving)
            {
                RemoveTree(folder);
                continue;
            }
            Entry entry;
            if (record->phase == GenJobPhase::Running)
            {
                if (SupervisorAlive(*record, folder))
                {
                    // A cancel that was under way when Gibson went: it goes on.
                    entry.stopping = Exists(folder + "/" + CancelledFile);
                }
                else
                {
                    const GenJobEnd end = DecideGenJobEnd(TraceOf(folder), m_settings.timeoutSeconds, false);
                    record->phase = end.phase;
                    record->exitCode = end.exitCode;
                    record->outcome = end.outcome;
                    record->endedAt = Now();
                    record->pid = 0;
                    Save(*record);
                }
            }
            m_nextSeq = std::max(m_nextSeq, record->seq + 1);
            entry.record = std::move(*record);
            m_jobs[entry.record.id] = std::move(entry);
        }

        // What each needs, and the slots the running ones hold (in their order, so the oldest keeps its own).
        std::vector<Entry*> ordered;
        for (auto& [id, entry] : m_jobs)
        {
            ordered.push_back(&entry);
        }
        std::sort(ordered.begin(), ordered.end(), [](const Entry* a, const Entry* b) { return a->record.seq < b->record.seq; });
        std::vector<GenSlotMap> held;
        for (Entry* entry : ordered)
        {
            GenJobRecord& job = entry->record;
            if (GenJobEnded(job.phase))
            {
                continue;
            }
            bool changed = false;
            if (job.needs.empty())
            {
                job.needs = OlderJobNeeds(m_settings.limits);
                changed = true;
            }
            if (job.phase == GenJobPhase::Running)
            {
                if (!SlotsMatch(job.slots, job.needs))
                {
                    job.slots = TakeGenSlots(held, job.needs);
                    changed = true;
                }
                held.push_back(job.slots);
            }
            else if (const std::string refusal = GenNeedsRefusal(m_settings.limits, job.needs); !refusal.empty())
            {
                // The limits changed while it waited: it can never run here now.
                job.phase = GenJobPhase::Failed;
                job.outcome = refusal;
                job.endedAt = Now();
                changed = true;
            }
            if (changed)
            {
                Save(job);
            }
        }
    }

    void GenJobs::Run()
    {
        std::unique_lock lock(m_mutex);
        while (!m_stop)
        {
            // Followers whose job ended.
            if (!m_followersDone.empty())
            {
                std::vector<std::thread> done;
                for (const std::string& id : m_followersDone)
                {
                    const auto found = m_followers.find(id);
                    if (found != m_followers.end())
                    {
                        done.push_back(std::move(found->second));
                        m_followers.erase(found);
                    }
                }
                m_followersDone.clear();
                lock.unlock();
                for (std::thread& follower : done)
                {
                    follower.join();
                }
                lock.lock();
                continue;
            }
            // A follower for each running job that has none: new ones, and ones found running when Gibson started.
            bool spawned = false;
            for (auto& [id, entry] : m_jobs)
            {
                if (entry.record.phase == GenJobPhase::Running && !entry.followed)
                {
                    entry.followed = true;
                    m_followers[id] = std::thread([this, id = id, launch = entry.launch] { Follow(id, launch); });
                    spawned = true;
                }
            }
            if (spawned)
            {
                continue;
            }
            if (CanStart() && StartWhatFits() > 0)
            {
                lock.unlock();
                TellQueue();
                lock.lock();
                continue;
            }
            m_changed.wait(lock);
        }
        // Gibson is going away: the followers let go of their jobs, which run on.
        std::vector<std::thread> followers;
        for (auto& [id, follower] : m_followers)
        {
            followers.push_back(std::move(follower));
        }
        m_followers.clear();
        m_followersDone.clear();
        lock.unlock();
        for (std::thread& follower : followers)
        {
            follower.join();
        }
    }

    void GenJobs::Follow(const std::string& id, bool launch)
    {
        if (!launch || Launch(id))
        {
            Supervise(id);
        }
        {
            std::lock_guard lock(m_mutex);
            m_followersDone.push_back(id);
        }
        m_changed.notify_all();
    }

    bool GenJobs::Launch(const std::string& id)
    {
        const std::string folder = Folder(id);
        GenSlotMap slots;
        {
            std::lock_guard lock(m_mutex);
            const auto found = m_jobs.find(id);
            if (found != m_jobs.end())
            {
                slots = found->second.record.slots;
            }
        }
        std::vector<std::pair<std::string, std::string>> environment = GenSlotsEnvironment(m_settings.limits, slots);
        for (auto& variable : GenCommandEnvironment(m_settings))
        {
            environment.push_back(std::move(variable));
        }
        const std::string script = GenWorkerScript(m_settings.command, "run", folder, environment);
        const pid_t pid = SpawnDetached(GenSupervisorArgv(m_settings.timeoutSeconds, Shell(), script), folder);
        {
            std::lock_guard lock(m_mutex);
            const auto found = m_jobs.find(id);
            if (found == m_jobs.end())
            {
                return false;
            }
            Entry& entry = found->second;
            entry.launch = false;
            if (pid > 0)
            {
                entry.record.pid = pid;
                const std::optional<ProcStat> stat = StatOf(pid);
                entry.record.pidStart = stat ? stat->start : 0;
                entry.record.boot = BootId();
                Save(entry.record);
            }
        }
        if (pid <= 0)
        {
            Finish(id, GenJobEnd{GenJobPhase::Failed, -1, CannotStart});
            return false;
        }
        return true;
    }

    void GenJobs::Supervise(const std::string& id)
    {
        GenJobRecord job;
        {
            std::lock_guard lock(m_mutex);
            const auto found = m_jobs.find(id);
            if (found == m_jobs.end() || found->second.record.phase != GenJobPhase::Running)
            {
                return;
            }
            job = found->second.record;
        }
        const std::string folder = Folder(id);
        const std::string logPath = folder + "/" + LogFile;
        const std::shared_ptr<GenJobState> own = m_settings.board->Begin(id, job.peer, job.label, job.startedAt, id, job.needs);
        GenJobState& state = *own;
        const GenJobRef ref{id, job.peer, job.label, job.needs};

        // What the log already holds (a job that ran on while Gibson was away) is
        // taken in quietly and told once; after that, line by line as it comes.
        bool quiet = true;
        std::optional<std::string> lastWorker;
        std::optional<GenProgress> lastProgress;
        LineSplitter lines;
        auto line = [&](std::string text) {
            const std::optional<std::string> named = ParseGenWorkerLine(text);
            const std::optional<GenProgress> progress = state.Line(text);
            if (quiet)
            {
                lastWorker = named ? named : lastWorker;
                lastProgress = progress ? progress : lastProgress;
                return;
            }
            if (named && m_settings.workerNamed)
            {
                m_settings.workerNamed(ref, *named);
            }
            if (progress && m_settings.progressed)
            {
                m_settings.progressed(ref, *progress);
            }
        };
        int fd = -1;
        std::vector<char> buffer(ReadBytes);
        auto readLog = [&] {
            if (fd < 0)
            {
                // The supervisor makes it when it starts the worker.
                fd = open(logPath.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
            }
            ssize_t got = 0;
            while (fd >= 0 && (got = read(fd, buffer.data(), buffer.size())) > 0)
            {
                lines.Feed(std::string_view(buffer.data(), static_cast<size_t>(got)), line);
            }
        };
        readLog();
        quiet = false;
        if (m_settings.started)
        {
            m_settings.started(ref, job.startedAt > 0 ? std::min(job.startedAt, Now()) : Now());
        }
        if (lastWorker && m_settings.workerNamed)
        {
            m_settings.workerNamed(ref, *lastWorker);
        }
        if (lastProgress && m_settings.progressed)
        {
            m_settings.progressed(ref, *lastProgress);
        }

        while (true)
        {
            readLog();
            std::unique_lock lock(m_mutex);
            if (m_stop)
            {
                // Gibson is going away; the job is not.
                if (fd >= 0)
                {
                    close(fd);
                }
                return;
            }
            Entry& entry = m_jobs.at(id);
            job = entry.record;
            if (!SupervisorAlive(job, folder))
            {
                break;
            }
            if (state.StopRequested() && !entry.stopping)
            {
                entry.stopping = true;
                WriteFile(folder + "/" + CancelledFile, StoppedHere);
            }
            const pid_t group = SupervisorPid(job, folder);
            // Never 0 or 1: kill(-0) would be Gibson's own group.
            if (entry.stopping && !entry.killed && group > 1)
            {
                const auto now = std::chrono::steady_clock::now();
                if (!entry.signalled)
                {
#ifdef _WIN32
                    KillProcessTree(static_cast<unsigned long>(group));
                    entry.killed = true;
#else
                    kill(-group, SIGTERM);
#endif
                    entry.signalled = true;
                    entry.killAt = now + std::chrono::milliseconds(StopGraceMs);
                }
                else if (now >= entry.killAt)
                {
#ifndef _WIN32
                    kill(-group, SIGKILL);
#endif
                    entry.killed = true;
                }
            }
            m_changed.wait_for(lock, std::chrono::milliseconds(PollMs));
        }
        readLog();
        lines.Flush(line);
        if (fd >= 0)
        {
            close(fd);
        }
        Finish(id, DecideGenJobEnd(TraceOf(folder), m_settings.timeoutSeconds, true));
    }

    void GenJobs::Finish(const std::string& id, const GenJobEnd& end)
    {
        const std::shared_ptr<GenJobState> state = m_settings.board->Find(id);
        const GenJobSnapshot snapshot = state ? state->Snapshot() : GenJobSnapshot{};
        const bool ours = snapshot.running;
        GenJobRecord job;
        {
            std::lock_guard lock(m_mutex);
            const auto found = m_jobs.find(id);
            if (found == m_jobs.end())
            {
                return;
            }
            Entry& entry = found->second;
            entry.record.phase = end.phase;
            entry.record.exitCode = end.exitCode;
            entry.record.outcome = end.outcome;
            entry.record.endedAt = Now();
            entry.record.pid = 0;
            entry.record.slots.clear();
            if (ours)
            {
                entry.record.worker = snapshot.worker;
                entry.record.progress = snapshot.progress;
                entry.record.message = snapshot.message;
            }
            entry.stopping = entry.signalled = entry.killed = false;
            Save(entry.record);
            job = entry.record;
        }
        m_changed.notify_all();
        if (ours)
        {
            m_settings.board->End(id, end.outcome, Now());
        }
        if (m_settings.ended)
        {
            m_settings.ended(GenJobRef{id, job.peer, job.label}, end.outcome);
        }
    }

    void GenJobs::TellQueue() const
    {
        if (!m_settings.queueChanged)
        {
            return;
        }
        std::vector<GenQueuedJob> line;
        {
            std::lock_guard lock(m_mutex);
            std::vector<const GenJobRecord*> waiting;
            for (const auto& [id, entry] : m_jobs)
            {
                if (entry.record.phase == GenJobPhase::Queued)
                {
                    waiting.push_back(&entry.record);
                }
            }
            std::sort(waiting.begin(), waiting.end(), [](const GenJobRecord* a, const GenJobRecord* b) { return a->seq < b->seq; });
            for (const GenJobRecord* job : waiting)
            {
                line.push_back({job->id, job->label, job->worker, job->needs});
            }
        }
        m_settings.queueChanged(std::move(line));
    }

    std::optional<std::string> GenJobs::BeginAttached(const std::vector<std::string>& needs, GenSlotMap& slots)
    {
        std::lock_guard lock(m_mutex);
        const std::vector<GenSlotMap> held = Held();
        if (m_stop || !GenFitsBehind(m_settings.limits, held, LineNeeds(), needs))
        {
            return std::nullopt;
        }
        slots = TakeGenSlots(held, needs);
        const std::string key = m_settings.board->NewAttachedKey();
        m_attached[key] = slots;
        return key;
    }

    void GenJobs::EndAttached(const std::string& key)
    {
        {
            std::lock_guard lock(m_mutex);
            m_attached.erase(key);
        }
        m_changed.notify_all();
    }

    GenLimits GenJobs::Limits() const
    {
        GenLimits limits = m_settings.limits;
        if (m_settings.capabilities)
        {
            limits.capabilities = m_settings.capabilities();
        }
        return limits;
    }

    std::string GenJobs::SlotsJson() const
    {
        // Read before the lock: it may read gibson.conf.
        const GenLimits limits = Limits();
        std::lock_guard lock(m_mutex);
        return GenSlotsJson(limits, Held(), LineNeeds());
    }

    std::string GenJobs::SlotsText() const
    {
        std::lock_guard lock(m_mutex);
        return GenSlotsText(m_settings.limits, Held());
    }

    std::optional<std::string> GenJobs::Create(const std::string& peer, const GenRequest& request, std::string& error)
    {
        if (m_folder.empty())
        {
            error = "Detached jobs are off on that computer.";
            return std::nullopt;
        }
        const std::vector<std::string> needs = GenNeedsOrDefault(request.needs);
        error = GenNeedsRefusal(m_settings.limits, needs);
        if (!error.empty())
        {
            return std::nullopt;
        }
        std::lock_guard lock(m_mutex);
        if (m_jobs.size() >= static_cast<size_t>(MaxGenJobsKept))
        {
            error = "That computer keeps " + std::to_string(MaxGenJobsKept) + " jobs already: fetch or remove some first.";
            return std::nullopt;
        }
        error = "Cannot make a job folder on that computer.";
        if (g_mkdir_with_parents(m_folder.c_str(), FolderMode) != 0)
        {
            return std::nullopt;
        }
        std::string id;
        for (int tries = 0; tries < NewIdTries && id.empty(); ++tries)
        {
            const std::string candidate = NewGenJobId();
            if (m_jobs.count(candidate) == 0 && g_mkdir(Folder(candidate).c_str(), FolderMode) == 0)
            {
                id = candidate;
            }
        }
        if (id.empty())
        {
            return std::nullopt;
        }
        const std::string folder = Folder(id);
        if (g_mkdir((folder + "/" + InputsName).c_str(), FolderMode) != 0 || g_mkdir((folder + "/" + OutName).c_str(), FolderMode) != 0 ||
            !WriteFile(folder + "/" + SpecFile, request.spec))
        {
            RemoveTree(folder);
            return std::nullopt;
        }
        Entry entry;
        entry.record.id = id;
        entry.record.label = request.label;
        entry.record.peer = peer;
        entry.record.phase = GenJobPhase::Receiving;
        entry.record.seq = m_nextSeq++;
        entry.record.sentAt = Now();
        entry.record.needs = needs;
        entry.record.worker = GenSpecWorker(request.spec);
        Save(entry.record);
        m_jobs[id] = std::move(entry);
        error.clear();
        return id;
    }

    void GenJobs::Discard(const std::string& id)
    {
        {
            std::lock_guard lock(m_mutex);
            const auto found = m_jobs.find(id);
            if (found == m_jobs.end() || found->second.record.phase != GenJobPhase::Receiving)
            {
                return;
            }
            m_jobs.erase(found);
        }
        RemoveTree(Folder(id));
    }

    int GenJobs::Enqueue(const std::string& id)
    {
        int position = 0;
        {
            std::lock_guard lock(m_mutex);
            const auto found = m_jobs.find(id);
            if (found == m_jobs.end() || found->second.record.phase != GenJobPhase::Receiving)
            {
                return 0;
            }
            Entry& entry = found->second;
            entry.record.phase = GenJobPhase::Queued;
            entry.record.sentAt = Now();
            // Settled here, not on the runner's thread, so STARTED is true when it is said.
            if (CanStart())
            {
                StartWhatFits();
            }
            if (entry.record.phase == GenJobPhase::Queued)
            {
                Save(entry.record);
                position = PositionOf(id);
            }
        }
        m_changed.notify_all();
        TellQueue();
        return position;
    }

    std::string GenJobs::Folder(const std::string& id) const
    {
        return m_folder + "/" + id;
    }

    std::string GenJobs::InputsFolder(const std::string& id) const
    {
        return Folder(id) + "/" + InputsName;
    }

    std::string GenJobs::OutFolder(const std::string& id) const
    {
        return Folder(id) + "/" + OutName;
    }

    std::string GenJobs::LogPath(const std::string& id) const
    {
        return Folder(id) + "/" + LogFile;
    }

    std::optional<GenJobListing> GenJobs::Find(const std::string& id) const
    {
        std::lock_guard lock(m_mutex);
        const auto found = m_jobs.find(id);
        if (found == m_jobs.end() || found->second.record.phase == GenJobPhase::Receiving)
        {
            return std::nullopt;
        }
        return ListingOf(found->second);
    }

    std::vector<GenJobListing> GenJobs::List() const
    {
        std::vector<GenJobListing> jobs;
        {
            std::lock_guard lock(m_mutex);
            for (const auto& [id, entry] : m_jobs)
            {
                if (entry.record.phase != GenJobPhase::Receiving)
                {
                    jobs.push_back(ListingOf(entry));
                }
            }
        }
        std::sort(jobs.begin(), jobs.end(), [](const GenJobListing& a, const GenJobListing& b) {
            const int rankA = PhaseRank(a.record.phase);
            const int rankB = PhaseRank(b.record.phase);
            return rankA != rankB ? rankA < rankB : a.record.seq < b.record.seq;
        });
        return jobs;
    }

    bool GenJobs::AttachedRunning() const
    {
        std::lock_guard lock(m_mutex);
        return !m_attached.empty();
    }

    int GenJobs::Queued() const
    {
        std::lock_guard lock(m_mutex);
        return CountQueued();
    }

    std::optional<GenJobPhase> GenJobs::Cancel(const std::string& id, const std::string& reason, std::string& error)
    {
        std::unique_lock lock(m_mutex);
        auto found = m_jobs.find(id);
        if (found == m_jobs.end() || found->second.record.phase == GenJobPhase::Receiving)
        {
            error = NoSuchJob;
            return std::nullopt;
        }
        Entry& entry = found->second;
        if (GenJobEnded(entry.record.phase))
        {
            error = "That job has ended already (" + std::string(GenJobPhaseName(entry.record.phase)) + ").";
            return std::nullopt;
        }
        if (entry.record.phase == GenJobPhase::Queued)
        {
            entry.record.phase = GenJobPhase::Cancelled;
            entry.record.outcome = reason;
            entry.record.endedAt = Now();
            Save(entry.record);
            lock.unlock();
            m_changed.notify_all();
            TellQueue();
            return GenJobPhase::Cancelled;
        }
        // Running: the runner's thread signals it (it knows when TERM went out and KILL is due).
        if (!entry.stopping)
        {
            entry.stopping = true;
            WriteFile(Folder(id) + "/" + CancelledFile, reason);
        }
        m_changed.notify_all();
        m_changed.wait_for(lock, std::chrono::milliseconds(CancelWaitMs), [&] {
            found = m_jobs.find(id);
            return m_stop || found == m_jobs.end() || GenJobEnded(found->second.record.phase);
        });
        found = m_jobs.find(id);
        return found == m_jobs.end() ? GenJobPhase::Cancelled : found->second.record.phase;
    }

    bool GenJobs::Remove(const std::string& id, std::string& error)
    {
        {
            std::lock_guard lock(m_mutex);
            const auto found = m_jobs.find(id);
            if (found == m_jobs.end() || found->second.record.phase == GenJobPhase::Receiving)
            {
                error = NoSuchJob;
                return false;
            }
            if (!GenJobEnded(found->second.record.phase))
            {
                error = "That job has not ended yet: cancel it first.";
                return false;
            }
            m_jobs.erase(found);
        }
        m_changed.notify_all();
        RemoveTree(Folder(id));
        return true;
    }

    void GenJobs::WaitForChange(int ms) const
    {
        std::unique_lock lock(m_mutex);
        m_changed.wait_for(lock, std::chrono::milliseconds(ms));
    }

    void GenJobs::Save(const GenJobRecord& record) const
    {
        if (!WriteFile(Folder(record.id) + "/" + RecordFile, EncodeGenJobRecord(record)))
        {
            std::cerr << "gen: cannot write " << Folder(record.id) << "/" << RecordFile << std::endl;
        }
    }

    bool GenJobs::CanStart() const
    {
        // Whether there is room is StartWhatFits's to say.
        return !m_stop && m_settings.enabled && !m_settings.command.empty();
    }

    std::vector<GenSlotMap> GenJobs::Held() const
    {
        std::vector<GenSlotMap> held;
        for (const auto& [id, entry] : m_jobs)
        {
            if (entry.record.phase == GenJobPhase::Running)
            {
                held.push_back(entry.record.slots);
            }
        }
        for (const auto& [key, slots] : m_attached)
        {
            held.push_back(slots);
        }
        return held;
    }

    std::vector<std::vector<std::string>> GenJobs::LineNeeds() const
    {
        std::vector<const GenJobRecord*> line;
        for (const auto& [id, entry] : m_jobs)
        {
            if (entry.record.phase == GenJobPhase::Queued)
            {
                line.push_back(&entry.record);
            }
        }
        std::sort(line.begin(), line.end(), [](const GenJobRecord* a, const GenJobRecord* b) { return a->seq < b->seq; });
        std::vector<std::vector<std::string>> needs;
        for (const GenJobRecord* job : line)
        {
            needs.push_back(job->needs);
        }
        return needs;
    }

    int GenJobs::StartWhatFits()
    {
        const std::vector<Entry*> line = Line();
        std::vector<std::vector<std::string>> needs;
        for (const Entry* entry : line)
        {
            needs.push_back(entry->record.needs);
        }
        const std::vector<size_t> picks = PickGenStarts(m_settings.limits, Held(), needs);
        for (const size_t pick : picks)
        {
            Entry& entry = *line[pick];
            // Taken one after the other, so each gets a slot the one before did not.
            entry.record.slots = TakeGenSlots(Held(), entry.record.needs);
            Promote(entry);
        }
        return static_cast<int>(picks.size());
    }


    std::vector<GenJobs::Entry*> GenJobs::Line()
    {
        std::vector<Entry*> line;
        for (auto& [id, entry] : m_jobs)
        {
            if (entry.record.phase == GenJobPhase::Queued)
            {
                line.push_back(&entry);
            }
        }
        std::sort(line.begin(), line.end(), [](const Entry* a, const Entry* b) { return a->record.seq < b->record.seq; });
        return line;
    }

    int GenJobs::PositionOf(const std::string& id) const
    {
        const auto found = m_jobs.find(id);
        if (found == m_jobs.end() || found->second.record.phase != GenJobPhase::Queued)
        {
            return 0;
        }
        const uint64_t seq = found->second.record.seq;
        return 1 + static_cast<int>(std::count_if(m_jobs.begin(), m_jobs.end(), [&](const auto& job) {
            return job.second.record.phase == GenJobPhase::Queued && job.second.record.seq < seq;
        }));
    }

    int GenJobs::CountQueued() const
    {
        return static_cast<int>(
            std::count_if(m_jobs.begin(), m_jobs.end(), [](const auto& job) { return job.second.record.phase == GenJobPhase::Queued; }));
    }

    void GenJobs::Promote(Entry& entry)
    {
        entry.record.phase = GenJobPhase::Running;
        entry.record.startedAt = Now();
        entry.record.pid = 0;
        entry.record.pidStart = 0;
        entry.record.boot.clear();
        entry.launch = true;
        entry.followed = false;
        // Saved before the supervisor exists: a Gibson that dies in between finds its pid file.
        Save(entry.record);
        m_changed.notify_all();
    }

    GenJobListing GenJobs::ListingOf(const Entry& entry) const
    {
        GenJobListing listing;
        listing.record = entry.record;
        listing.position = PositionOf(entry.record.id);
        if (entry.record.phase == GenJobPhase::Running)
        {
            const std::shared_ptr<GenJobState> state = m_settings.board->Find(entry.record.id);
            const GenJobSnapshot snapshot = state ? state->Snapshot() : GenJobSnapshot{};
            if (snapshot.running)
            {
                listing.record.worker = snapshot.worker;
                listing.record.progress = snapshot.progress;
                listing.record.message = snapshot.message;
            }
        }
        return listing;
    }
}
