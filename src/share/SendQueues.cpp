#include "SendQueues.h"

#include "ShareClock.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef _WIN32
#include "WinPort.h"
#endif

#include <algorithm>
#include <condition_variable>
#include <deque>

namespace Gibson
{
    namespace
    {
        constexpr double ProgressMinGapSeconds = 0.1;
        // How many separate drops may wait for one computer, and how many of
        // their next ones are named on its door.
        constexpr size_t MaxQueuedJobs = 64;
        constexpr size_t MaxWaitingShown = 3;

        constexpr const char* WentAway = "The other computer went away.";
        constexpr const char* StoppedAnswering = "The other computer stopped answering.";
    }

    struct SendJob
    {
        SendPlan plan;
        std::function<void(const SendProgress&)> progress;
        // What the door calls it.
        std::string label;
    };

    // One computer's line of sends. Touched by its worker, by planners and by
    // the main thread, under SendQueues::m_mutex.
    struct SendQueue
    {
        std::deque<std::shared_ptr<SendJob>> pending;
        bool running{};
        std::atomic<bool> cancel{false};
        // The totals of what is queued or moving now; cleared when the line empties.
        int filesDone{}, filesTotal{};
        uint64_t bytesDone{}, bytesTotal{};
        // What came of it so far, for one summary when it empties.
        int sessionFiles{}, sessionFailures{};
        std::string current;
        // Drops enter the line in the order they were dropped, however long each took to plan.
        uint64_t nextTicket{}, servingTicket{};
        std::condition_variable turn;
    };

    // Drains one line over one connection. Runs on a worker thread.
    class SendQueueRunner
    {
    public:
        SendQueueRunner(SendQueues& owner, std::string fingerprint, std::shared_ptr<SendQueue> queue, std::string address, uint16_t port)
            : m_owner{owner}
            , m_fingerprint{std::move(fingerprint)}
            , m_queuePtr{std::move(queue)}
            , m_q{*m_queuePtr}
            , m_address{std::move(address)}
            , m_port{port}
            , m_buffer(ChunkBytes)
        {
        }

        void Run();
        void PostStatus();

    private:
        // How far one drop got, for accounting when it ends.
        struct Outcome
        {
            int sentFiles{}, accountedFiles{};
            uint64_t accountedBytes{};
            bool failed{};
            std::string why;
        };

        bool Cancelled() const { return m_q.cancel.load() || m_owner.m_pool.Stopping(); }
        bool Connect();
        std::shared_ptr<SendJob> TakeNext();
        std::shared_ptr<SendJob> PopPending();
        void FailRest(const std::string& why);
        void End(const SendJob& job, bool ok, const std::string& why, const Outcome& outcome);
        void EndUnsent(const SendJob& job, const std::string& why);
        void Transfer(const SendJob& job, Outcome& outcome);
        bool MakeFolder(const SendOp& op, Outcome& outcome);
        bool SendFile(const SendOp& op, Outcome& outcome);
        bool Stream(int fd, const SendOp& op, Outcome& outcome);
        void Report();

        SendQueues& m_owner;
        std::string m_fingerprint;
        std::shared_ptr<SendQueue> m_queuePtr;
        SendQueue& m_q;
        std::string m_address;
        uint16_t m_port;
        TrackedChannel m_channel;
        std::vector<char> m_buffer;
        double m_lastPost{};
    };

    void SendQueueRunner::PostStatus()
    {
        SendStatus status;
        bool idle = false;
        {
            std::lock_guard lock(m_owner.m_mutex);
            status.fraction = m_q.bytesTotal > 0
                ? static_cast<float>(static_cast<double>(m_q.bytesDone) / static_cast<double>(m_q.bytesTotal))
                : static_cast<float>(m_q.filesDone) / static_cast<float>(std::max(1, m_q.filesTotal));
            status.fraction = std::min(1.0f, status.fraction);
            status.current = m_q.current;
            status.filesDone = m_q.filesDone;
            status.filesTotal = m_q.filesTotal;
            status.queued = static_cast<int>(m_q.pending.size());
            for (const auto& job : m_q.pending)
            {
                if (status.waiting.size() >= MaxWaitingShown)
                {
                    break;
                }
                status.waiting.push_back(job->label);
            }
            idle = m_q.pending.empty() && m_q.filesDone >= m_q.filesTotal;
        }
        SendQueues* owner = &m_owner;
        m_owner.m_pool.Post([owner, fingerprint = m_fingerprint, status, idle] { owner->m_changed(fingerprint, status, idle); });
    }

    bool SendQueueRunner::Connect()
    {
        std::string error;
        m_channel = m_owner.m_client.Connect(m_address, m_port, m_fingerprint, error);
        return static_cast<bool>(m_channel);
    }

    void SendQueueRunner::Report()
    {
        const double now = Now();
        if (now - m_lastPost >= ProgressMinGapSeconds)
        {
            m_lastPost = now;
            PostStatus();
        }
    }

    // The next drop to send, or null when the line is empty (which resets it).
    std::shared_ptr<SendJob> SendQueueRunner::TakeNext()
    {
        std::lock_guard lock(m_owner.m_mutex);
        if (m_q.pending.empty())
        {
            // Line empty: the next drop starts a fresh one.
            m_q.running = false;
            m_q.cancel = false;
            m_q.filesDone = m_q.filesTotal = 0;
            m_q.bytesDone = m_q.bytesTotal = 0;
            m_q.sessionFiles = m_q.sessionFailures = 0;
            m_q.current.clear();
            return nullptr;
        }
        auto job = m_q.pending.front();
        m_q.pending.pop_front();
        m_q.current = job->label;
        return job;
    }

    std::shared_ptr<SendJob> SendQueueRunner::PopPending()
    {
        std::lock_guard lock(m_owner.m_mutex);
        if (m_q.pending.empty())
        {
            return nullptr;
        }
        auto next = m_q.pending.front();
        m_q.pending.pop_front();
        return next;
    }

    // When nothing can be done any more, the rest of the line fails the same way.
    void SendQueueRunner::FailRest(const std::string& why)
    {
        while (const auto next = PopPending())
        {
            EndUnsent(*next, why);
        }
    }

    void SendQueueRunner::EndUnsent(const SendJob& job, const std::string& why)
    {
        End(job, false, why, {});
    }

    // One drop is over: what moved counts, what did not is written off, and
    // its own callback hears how it went (with the line's summary if last).
    void SendQueueRunner::End(const SendJob& job, bool ok, const std::string& why, const Outcome& outcome)
    {
        bool last = false;
        int summaryFiles = 0, failures = 0;
        {
            std::lock_guard lock(m_owner.m_mutex);
            m_q.bytesDone += job.plan.bytes - outcome.accountedBytes;
            m_q.filesDone += job.plan.files - outcome.accountedFiles;
            m_q.sessionFiles += outcome.sentFiles;
            m_q.sessionFailures += ok ? 0 : 1;
            last = m_q.pending.empty();
            summaryFiles = m_q.sessionFiles;
            failures = m_q.sessionFailures;
        }
        const int total = job.plan.files;
        const int sentFiles = outcome.sentFiles;
        const auto callback = job.progress;
        m_owner.m_pool.Post([callback, ok, why, sentFiles, total, last, summaryFiles, failures] {
            SendProgress done;
            done.fraction = ok ? 1.0f : 0.0f;
            done.filesDone = sentFiles;
            done.filesTotal = total;
            done.finished = true;
            done.ok = ok;
            done.error = why;
            done.queueDone = last;
            done.queueFiles = summaryFiles;
            done.queueFailures = failures;
            callback(done);
        });
        PostStatus();
    }

    bool SendQueueRunner::MakeFolder(const SendOp& op, Outcome& outcome)
    {
        Fields reply;
        if (BulkClient::Exchange(*m_channel, {"MKDIR", op.folder, op.name}, reply))
        {
            return true;
        }
        outcome.why = BulkClient::ReasonOf(reply, StoppedAnswering);
        return false;
    }

    // Sends the bytes of one open file after its PUT was accepted.
    bool SendQueueRunner::Stream(int fd, const SendOp& op, Outcome& outcome)
    {
        uint64_t left = op.size;
        while (left > 0)
        {
            if (Cancelled())
            {
                outcome.why = WentAway;
                return false;
            }
            const ssize_t got = read(fd, m_buffer.data(), std::min<uint64_t>(left, m_buffer.size()));
            if (got <= 0 || !m_channel->WriteAll(m_buffer.data(), static_cast<size_t>(got)))
            {
                return false;
            }
            left -= static_cast<uint64_t>(got);
            {
                std::lock_guard lock(m_owner.m_mutex);
                m_q.bytesDone += static_cast<uint64_t>(got);
            }
            outcome.accountedBytes += static_cast<uint64_t>(got);
            Report();
        }
        return true;
    }

    bool SendQueueRunner::SendFile(const SendOp& op, Outcome& outcome)
    {
        {
            std::lock_guard lock(m_owner.m_mutex);
            m_q.current = op.name;
        }
        Report();
        const int fd = open(op.path.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
        struct stat info;
        if (fd < 0 || fstat(fd, &info) != 0 || !S_ISREG(info.st_mode) || static_cast<uint64_t>(info.st_size) != op.size)
        {
            if (fd >= 0)
            {
                close(fd);
            }
            // Changed since it was planned: leave it out, keep going.
            std::lock_guard lock(m_owner.m_mutex);
            m_q.bytesDone += op.size;
            ++m_q.filesDone;
            outcome.accountedBytes += op.size;
            ++outcome.accountedFiles;
            return true;
        }
        Fields reply;
        if (!BulkClient::Exchange(*m_channel, {"PUT", op.folder, op.name, std::to_string(op.size)}, reply))
        {
            close(fd);
            outcome.why = BulkClient::ReasonOf(reply, StoppedAnswering);
            return false;
        }
        const bool streamed = Stream(fd, op, outcome);
        close(fd);
        if (!streamed || !m_channel->ReadFrame(reply) || reply.empty() || reply[0] != "OK")
        {
            if (outcome.why.empty())
            {
                outcome.why = BulkClient::ReasonOf(reply, "The transfer was cut short.");
            }
            return false;
        }
        {
            std::lock_guard lock(m_owner.m_mutex);
            ++m_q.filesDone;
        }
        ++outcome.accountedFiles;
        ++outcome.sentFiles;
        return true;
    }

    void SendQueueRunner::Transfer(const SendJob& job, Outcome& outcome)
    {
        for (const SendOp& op : job.plan.ops)
        {
            if (Cancelled())
            {
                outcome.why = WentAway;
                outcome.failed = true;
                return;
            }
            if (!(op.makeFolder ? MakeFolder(op, outcome) : SendFile(op, outcome)))
            {
                outcome.failed = true;
                return;
            }
        }
    }

    void SendQueueRunner::Run()
    {
        while (const auto job = TakeNext())
        {
            if (Cancelled())
            {
                EndUnsent(*job, WentAway);
                FailRest(WentAway);
                continue;
            }
            if (!m_channel && !Connect())
            {
                EndUnsent(*job, "Could not connect.");
                FailRest("Could not connect.");
                continue;
            }
            Outcome outcome;
            Transfer(*job, outcome);
            if (outcome.failed)
            {
                // The stream's state is unknown now: the next drop connects afresh.
                m_channel.Reset();
                End(*job, false, outcome.why, outcome);
                if (Cancelled())
                {
                    FailRest(outcome.why);
                }
                continue;
            }
            const std::string note = job->plan.skipped > 0 ? std::to_string(job->plan.skipped) + " items were skipped" : "";
            End(*job, true, note, outcome);
        }
        m_channel.Reset();
        PostStatus();
    }

    SendQueues::SendQueues(WorkerPool& pool, const BulkClient& client, StatusChanged changed)
        : m_pool{pool}
        , m_client{client}
        , m_changed{std::move(changed)}
    {
    }

    SendQueues::~SendQueues() = default;

    void SendQueues::Cancel(const std::string& fingerprint)
    {
        std::lock_guard lock(m_mutex);
        const auto found = m_queues.find(fingerprint);
        if (found != m_queues.end() && found->second->running)
        {
            found->second->cancel = true;
        }
    }

    void SendQueues::Send(const std::string& fingerprint, const std::string& address, uint16_t port, std::vector<std::string> paths,
        std::function<void(const SendProgress&)> progress)
    {
        // Drops get their place in line now, so a quick-to-plan drop cannot pass
        // a big one that was dropped first.
        std::shared_ptr<SendQueue> queue;
        uint64_t ticket = 0;
        {
            std::lock_guard lock(m_mutex);
            std::shared_ptr<SendQueue>& slot = m_queues[fingerprint];
            if (!slot)
            {
                slot = std::make_shared<SendQueue>();
            }
            queue = slot;
            ticket = queue->nextTicket++;
        }
        m_pool.Spawn([this, fingerprint, paths = std::move(paths), address, port, progress, queue, ticket] {
            auto job = std::make_shared<SendJob>();
            for (const std::string& path : paths)
            {
                PlanPath(path, "", 0, job->plan);
            }
            job->progress = progress;
            job->label = LabelFor(paths);
            bool lead = false;
            std::string refusal;
            {
                std::unique_lock lock(m_mutex);
                queue->turn.wait(lock, [&] { return queue->servingTicket == ticket; });
                if (job->plan.ops.empty())
                {
                    refusal = "Nothing to send (names starting with a dot, links and special files are skipped).";
                }
                else if (queue->pending.size() >= MaxQueuedJobs || queue->filesTotal - queue->filesDone + job->plan.files > MaxFilesPerSend)
                {
                    refusal = "Too many files are already waiting to be sent to that computer.";
                }
                else
                {
                    queue->filesTotal += job->plan.files;
                    queue->bytesTotal += job->plan.bytes;
                    queue->pending.push_back(job);
                    lead = !queue->running;
                    queue->running = true;
                }
                ++queue->servingTicket;
                queue->turn.notify_all();
            }
            if (!refusal.empty())
            {
                m_pool.Post([progress, refusal] {
                    SendProgress failed;
                    failed.finished = true;
                    failed.queueDone = true;
                    failed.queueFailures = 1;
                    failed.error = refusal;
                    progress(failed);
                });
                return;
            }
            SendQueueRunner runner(*this, fingerprint, queue, address, port);
            runner.PostStatus();
            if (lead)
            {
                runner.Run();
            }
        });
    }
}
