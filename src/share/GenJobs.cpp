#include "GenJobs.h"

#include "CommandLaunch.h"
#include "ShareClock.h"

#include <fcntl.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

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
            static const std::string boot = ReadSmall("/proc/sys/kernel/random/boot_id").value_or("");
            return boot;
        }

        std::optional<ProcStat> StatOf(int pid)
        {
            const std::optional<std::string> text = ReadSmall("/proc/" + std::to_string(pid) + "/stat");
            return text ? ParseProcStat(*text) : std::nullopt;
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
            char where[PATH_MAX];
            const std::string link = "/proc/" + std::to_string(pid) + "/cwd";
            const ssize_t length = readlink(link.c_str(), where, sizeof(where) - 1);
            g_autofree char* canonical = realpath(folder.c_str(), nullptr);
            return length > 0 && canonical != nullptr && std::string(where, static_cast<size_t>(length)) == canonical;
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
            if (null < 0 || pipe2(report, O_CLOEXEC) != 0)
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
                    close_range(STDERR_FILENO + 1, ~0U, 0);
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
        TellQueue(Queued());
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
    }

    void GenJobs::Run()
    {
        std::unique_lock lock(m_mutex);
        while (!m_stop)
        {
            if (Entry* running = Running())
            {
                const std::string id = running->record.id;
                const bool launch = running->launch;
                lock.unlock();
                if (!launch || Launch(id))
                {
                    Supervise(id);
                }
                lock.lock();
                continue;
            }
            if (CanStart())
            {
                std::vector<Entry*> line = Line();
                if (!line.empty())
                {
                    Promote(*line.front());
                    const int queued = CountQueued();
                    lock.unlock();
                    TellQueue(queued);
                    lock.lock();
                    continue;
                }
            }
            m_changed.wait(lock);
        }
    }

    bool GenJobs::Launch(const std::string& id)
    {
        const std::string folder = Folder(id);
        const pid_t pid = SpawnDetached(GenSupervisorArgv(m_settings.timeoutSeconds, Shell(), GenWorkerScript(m_settings.command, "run", folder)), folder);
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
        GenJobState& state = *m_settings.job;
        state.Start(job.peer, job.label, job.startedAt, id);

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
                m_settings.workerNamed(job.peer, job.label, *named);
            }
            if (progress && m_settings.progressed)
            {
                m_settings.progressed(job.peer, job.label, *progress);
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
            m_settings.started(job.peer, job.label);
        }
        if (lastWorker && m_settings.workerNamed)
        {
            m_settings.workerNamed(job.peer, job.label, *lastWorker);
        }
        if (lastProgress && m_settings.progressed)
        {
            m_settings.progressed(job.peer, job.label, *lastProgress);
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
                    kill(-group, SIGTERM);
                    entry.signalled = true;
                    entry.killAt = now + std::chrono::milliseconds(StopGraceMs);
                }
                else if (now >= entry.killAt)
                {
                    kill(-group, SIGKILL);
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
        const GenJobSnapshot snapshot = m_settings.job->Snapshot();
        const bool ours = snapshot.running && snapshot.id == id;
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
            m_settings.job->End(end.outcome, Now());
        }
        if (m_settings.ended)
        {
            m_settings.ended(job.peer, job.label, end.outcome);
        }
    }

    void GenJobs::TellQueue(int queued) const
    {
        if (m_settings.queueChanged)
        {
            m_settings.queueChanged(queued);
        }
    }

    bool GenJobs::BeginAttached()
    {
        std::lock_guard lock(m_mutex);
        if (m_attached || Running() || CountQueued() > 0)
        {
            return false;
        }
        m_attached = true;
        return true;
    }

    void GenJobs::EndAttached()
    {
        {
            std::lock_guard lock(m_mutex);
            m_attached = false;
        }
        m_changed.notify_all();
    }

    std::optional<std::string> GenJobs::Create(const std::string& peer, const GenRequest& request, std::string& error)
    {
        if (m_folder.empty())
        {
            error = "Detached jobs are off on that computer.";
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
        int queued = 0;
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
            const std::vector<Entry*> line = Line();
            if (CanStart() && line.front() == &entry)
            {
                // Settled here, not on the runner's thread, so STARTED is true when it is said.
                Promote(entry);
            }
            else
            {
                Save(entry.record);
                position = PositionOf(id);
            }
            queued = CountQueued();
        }
        m_changed.notify_all();
        TellQueue(queued);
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
        return m_attached;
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
            const int queued = CountQueued();
            lock.unlock();
            m_changed.notify_all();
            TellQueue(queued);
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
        if (m_stop || m_attached || !m_settings.enabled || m_settings.command.empty())
        {
            return false;
        }
        return std::none_of(m_jobs.begin(), m_jobs.end(), [](const auto& job) { return job.second.record.phase == GenJobPhase::Running; });
    }

    GenJobs::Entry* GenJobs::Running()
    {
        for (auto& [id, entry] : m_jobs)
        {
            if (entry.record.phase == GenJobPhase::Running)
            {
                return &entry;
            }
        }
        return nullptr;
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
            const GenJobSnapshot snapshot = m_settings.job->Snapshot();
            if (snapshot.running && snapshot.id == entry.record.id)
            {
                listing.record.worker = snapshot.worker;
                listing.record.progress = snapshot.progress;
                listing.record.message = snapshot.message;
            }
        }
        return listing;
    }
}
