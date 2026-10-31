// What this machine asks of another one: pairing, listing a folder,
// downloading a file and sending files and folders.

#include "ShareService.h"

#include "Names.h"

#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <iostream>
#include <thread>

namespace Gibson
{
    namespace
    {
        constexpr int PairReplyExtraSeconds = 15;
        constexpr double ProgressMinGapSeconds = 0.1;
        constexpr float ProgressMinStep = 0.01f;

        double Now()
        {
            return static_cast<double>(g_get_real_time()) / 1e6;
        }

        uint64_t Number(const std::string& text)
        {
            char* end = nullptr;
            const unsigned long long value = std::strtoull(text.c_str(), &end, 10);
            return end == text.c_str() || *end != '\0' ? 0 : value;
        }

        struct SendOp
        {
            bool makeFolder{};
            std::string folder;
            std::string name;
            std::string path;
            uint64_t size{};
        };

        // How many separate drops may wait for one computer, and how many of
        // their next ones are named on its door.
        constexpr size_t MaxQueuedJobs = 64;
        constexpr size_t MaxWaitingShown = 3;

        struct SendPlan
        {
            std::vector<SendOp> ops;
            uint64_t bytes{};
            int files{};
            int skipped{};
        };

        void PlanPath(const std::string& path, const std::string& folder, int depth, SendPlan& plan)
        {
            struct stat info;
            g_autofree char* base = g_path_get_basename(path.c_str());
            const std::string name = base;
            if (lstat(path.c_str(), &info) != 0 || !ValidFileName(name) || plan.files >= MaxFilesPerSend)
            {
                ++plan.skipped;
                return;
            }
            if (S_ISREG(info.st_mode))
            {
                plan.ops.push_back({false, folder, name, path, static_cast<uint64_t>(info.st_size)});
                plan.bytes += static_cast<uint64_t>(info.st_size);
                ++plan.files;
            }
            else if (S_ISDIR(info.st_mode) && depth < MaxFolderDepth)
            {
                plan.ops.push_back({true, folder, name, path, 0});
                const std::string inside = folder.empty() ? name : folder + "/" + name;
                if (DIR* dir = opendir(path.c_str()))
                {
                    std::vector<std::string> children;
                    while (const dirent* entry = readdir(dir))
                    {
                        const std::string child = entry->d_name;
                        if (child != "." && child != "..")
                        {
                            children.push_back(child);
                        }
                    }
                    closedir(dir);
                    std::sort(children.begin(), children.end());
                    for (const std::string& child : children)
                    {
                        PlanPath(path + "/" + child, inside, depth + 1, plan);
                    }
                }
            }
            else
            {
                // Links, devices and the like are not sent.
                ++plan.skipped;
            }
        }

        struct SendJob
        {
            SendPlan plan;
            std::function<void(const SendProgress&)> progress;
            // What the door calls it: the first name, and how many more.
            std::string label;
        };

        std::string LabelFor(const std::vector<std::string>& paths)
        {
            g_autofree char* base = g_path_get_basename(paths.front().c_str());
            const std::string first = SanitizeText(base, MaxNameBytes);
            return paths.size() == 1 ? first : first + " and " + std::to_string(paths.size() - 1) + " more";
        }
    }

    void ShareService::Spawn(std::function<void()> work)
    {
        {
            std::lock_guard lock(m_workMutex);
            ++m_workers;
        }
        std::thread([this, work = std::move(work)] {
            work();
            std::lock_guard lock(m_workMutex);
            --m_workers;
            m_workDone.notify_all();
        }).detach();
    }

    void ShareService::Pair(const std::string& fingerprint, std::function<void(const PairProgress&)> progress)
    {
        std::string address;
        uint16_t port = 0;
        if (!m_running || !m_table.Where(fingerprint, address, port))
        {
            progress({"", true, false, "That computer cannot be reached."});
            return;
        }
        Spawn([this, fingerprint, address, port, progress] {
            std::string error;
            std::unique_ptr<Channel> channel(Channel::Connect(address, port, m_identity, fingerprint, error));
            if (!channel)
            {
                Post([progress] { progress({"", true, false, "Could not connect."}); });
                return;
            }
            TrackChannel(channel.get(), true);
            const std::string code = PairingCode(m_identity.Fingerprint(), fingerprint);
            Post([progress, code] { progress({code, false, false, ""}); });
            channel->SetTimeout(PairPromptSeconds + PairReplyExtraSeconds);
            Fields reply;
            const bool answered = channel->WriteFrame({"PAIR", m_selfName}) && channel->ReadFrame(reply) && !reply.empty();
            TrackChannel(channel.get(), false);
            if (answered && reply[0] == "OK")
            {
                const std::string name = SanitizeText(reply.size() > 1 ? reply[1] : "", MaxPeerNameBytes);
                AddPaired(fingerprint, name, address);
                Post([this, fingerprint, name, progress, code] {
                    m_table.MarkPaired(fingerprint, name, Now());
                    Publish();
                    DialTick();
                    progress({code, true, true, ""});
                });
                return;
            }
            const std::string why = answered && reply.size() > 1 ? reply[1] : "no answer";
            const std::string text = why == "declined" ? "The other computer declined." : why == "busy" ? "The other computer is busy. Try again in a minute." : "Pairing failed (" + why + ").";
            Post([progress, code, text] { progress({code, true, false, text}); });
        });
    }

    void ShareService::List(const std::string& fingerprint, const std::string& relative, std::function<void(RemoteListing)> done)
    {
        std::string address;
        uint16_t port = 0;
        if (!m_running || !ValidRelativePath(relative) || !m_table.Paired(fingerprint) || !m_table.Where(fingerprint, address, port))
        {
            done({false, "That computer cannot be reached.", {}});
            return;
        }
        Spawn([this, fingerprint, relative, address, port, done] {
            RemoteListing listing;
            std::string error;
            std::unique_ptr<Channel> channel(Channel::Connect(address, port, m_identity, fingerprint, error));
            Fields reply;
            if (channel)
            {
                TrackChannel(channel.get(), true);
                if (channel->WriteFrame({"LIST", relative}) && channel->ReadFrame(reply) && !reply.empty() && reply[0] == "OK")
                {
                    listing.ok = true;
                    for (size_t i = 2; i + 4 <= reply.size() && listing.items.size() < static_cast<size_t>(MaxListItems); i += 4)
                    {
                        if (!ValidFileName(reply[i]) || (reply[i + 1] != "d" && reply[i + 1] != "f"))
                        {
                            continue;
                        }
                        listing.items.push_back({reply[i], reply[i + 1] == "d", Number(reply[i + 2]), static_cast<double>(Number(reply[i + 3]))});
                    }
                }
                else
                {
                    error = reply.size() > 1 ? reply[1] : "no answer";
                }
                TrackChannel(channel.get(), false);
            }
            listing.error = listing.ok ? "" : error;
            Post([done, listing = std::move(listing)]() mutable { done(std::move(listing)); });
        });
    }

    void ShareService::Fetch(const std::string& fingerprint, const std::string& relative, std::function<void(bool, const std::string&)> done)
    {
        std::string address;
        uint16_t port = 0;
        if (!m_running || relative.empty() || !ValidRelativePath(relative) || !m_table.Paired(fingerprint) ||
            !m_table.Where(fingerprint, address, port))
        {
            done(false, "That computer cannot be reached.");
            return;
        }
        Spawn([this, fingerprint, relative, address, port, done] {
            auto fail = [this, done](const std::string& why) {
                Post([done, why] { done(false, why); });
            };
            std::string error;
            std::unique_ptr<Channel> channel(Channel::Connect(address, port, m_identity, fingerprint, error));
            if (!channel)
            {
                fail("Could not connect.");
                return;
            }
            TrackChannel(channel.get(), true);
            struct Untrack
            {
                ShareService* self;
                Channel* channel;
                ~Untrack() { self->TrackChannel(channel, false); }
            } untrack{this, channel.get()};

            Fields reply;
            if (!channel->WriteFrame({"GET", relative}) || !channel->ReadFrame(reply) || reply.size() < 2 || reply[0] != "OK")
            {
                fail(reply.size() > 1 ? reply[1] : "no answer");
                return;
            }
            const uint64_t size = Number(reply[1]);
            struct statvfs space;
            if (size > MaxCacheBytes || m_cacheBytes + size > MaxCacheBytes ||
                (statvfs(m_settings.cacheFolder.c_str(), &space) == 0 &&
                    (size > static_cast<uint64_t>(space.f_bavail) * space.f_frsize ||
                        static_cast<uint64_t>(space.f_bavail) * space.f_frsize - size < FreeSpaceReserve)))
            {
                // The stream is out of step: just end it.
                fail("Not enough room to download that here.");
                return;
            }
            const std::string name = relative.substr(relative.rfind('/') == std::string::npos ? 0 : relative.rfind('/') + 1);
            char token[32];
            std::snprintf(token, sizeof(token), "%08x%08x", g_random_int(), g_random_int());
            const std::string folder = m_settings.cacheFolder + "/" + ShortFingerprint(fingerprint) + "-" + token;
            g_mkdir_with_parents(folder.c_str(), 0700);
            const std::string path = folder + "/" + name;
            const int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
            if (fd < 0)
            {
                fail("Cannot write the download.");
                return;
            }
            std::vector<char> buffer(ChunkBytes);
            uint64_t left = size;
            bool ok = true;
            while (ok && left > 0)
            {
                const size_t want = static_cast<size_t>(std::min<uint64_t>(left, buffer.size()));
                ok = channel->ReadExactly(buffer.data(), want) && write(fd, buffer.data(), want) == static_cast<ssize_t>(want);
                left -= want;
            }
            close(fd);
            if (!ok)
            {
                unlink(path.c_str());
                fail("The download was cut short.");
                return;
            }
            m_cacheBytes += size;
            Post([done, path] { done(true, path); });
        });
    }

    // One computer's line of sends: drops join it, and one worker drains it
    // over one connection. Touched by that worker, by planners and by the main
    // thread, under m_sendMutex.
    struct ShareService::SendQueue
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

    void ShareService::PostSendStatus(const std::string& fingerprint, const std::shared_ptr<SendQueue>& queue)
    {
        SendStatus status;
        bool idle = false;
        {
            std::lock_guard lock(m_sendMutex);
            status.fraction = queue->bytesTotal > 0
                ? static_cast<float>(static_cast<double>(queue->bytesDone) / static_cast<double>(queue->bytesTotal))
                : static_cast<float>(queue->filesDone) / static_cast<float>(std::max(1, queue->filesTotal));
            status.fraction = std::min(1.0f, status.fraction);
            status.current = queue->current;
            status.filesDone = queue->filesDone;
            status.filesTotal = queue->filesTotal;
            status.queued = static_cast<int>(queue->pending.size());
            for (const auto& job : queue->pending)
            {
                if (status.waiting.size() >= MaxWaitingShown)
                {
                    break;
                }
                status.waiting.push_back(job->label);
            }
            idle = queue->pending.empty() && queue->filesDone >= queue->filesTotal;
        }
        Post([this, fingerprint, status, idle] {
            if (idle)
            {
                m_progress.erase(fingerprint);
            }
            else
            {
                m_progress[fingerprint] = status;
            }
            Publish();
        });
    }

    void ShareService::CancelSending(const std::string& fingerprint)
    {
        std::lock_guard lock(m_sendMutex);
        const auto found = m_sendQueues.find(fingerprint);
        if (found != m_sendQueues.end() && found->second->running)
        {
            found->second->cancel = true;
        }
    }

    void ShareService::Send(const std::string& fingerprint, std::vector<std::string> paths, std::function<void(const SendProgress&)> progress)
    {
        std::string address;
        uint16_t port = 0;
        if (!m_running || paths.empty() || !m_table.Paired(fingerprint) || !m_table.Where(fingerprint, address, port))
        {
            SendProgress failed;
            failed.finished = true;
            failed.queueDone = true;
            failed.queueFailures = 1;
            failed.error = "That computer cannot be reached.";
            progress(failed);
            return;
        }
        // Drops get their place in line now, so a quick-to-plan drop cannot pass
        // a big one that was dropped first.
        std::shared_ptr<SendQueue> queue;
        uint64_t ticket = 0;
        {
            std::lock_guard lock(m_sendMutex);
            std::shared_ptr<SendQueue>& slot = m_sendQueues[fingerprint];
            if (!slot)
            {
                slot = std::make_shared<SendQueue>();
            }
            queue = slot;
            ticket = queue->nextTicket++;
        }
        Spawn([this, fingerprint, paths = std::move(paths), address, port, progress, queue, ticket] {
            auto refuse = [&](const std::string& why) {
                Post([progress, why] {
                    SendProgress failed;
                    failed.finished = true;
                    failed.queueDone = true;
                    failed.queueFailures = 1;
                    failed.error = why;
                    progress(failed);
                });
            };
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
                std::unique_lock lock(m_sendMutex);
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
                refuse(refusal);
                return;
            }
            PostSendStatus(fingerprint, queue);
            if (lead)
            {
                RunSendQueue(fingerprint, queue, address, port);
            }
        });
    }

    void ShareService::RunSendQueue(const std::string& fingerprint, const std::shared_ptr<SendQueue>& queue, const std::string& address, uint16_t port)
    {
        SendQueue& q = *queue;
        std::unique_ptr<Channel> channel;
        auto connect = [&] {
            std::string error;
            channel.reset(Channel::Connect(address, port, m_identity, fingerprint, error));
            if (channel)
            {
                TrackChannel(channel.get(), true);
            }
            return channel != nullptr;
        };
        auto drop = [&] {
            if (channel)
            {
                TrackChannel(channel.get(), false);
                channel.reset();
            }
        };
        auto cancelled = [&] { return q.cancel.load() || m_stopping.load(); };

        std::vector<char> buffer(ChunkBytes);
        double lastPost = 0;
        auto report = [&] {
            const double now = Now();
            if (now - lastPost >= ProgressMinGapSeconds)
            {
                lastPost = now;
                PostSendStatus(fingerprint, queue);
            }
        };

        // One drop is over: what moved counts, what did not is written off, and
        // its own callback hears how it went (with the line's summary if last).
        auto endJob = [&](const SendJob& job, bool ok, const std::string& why, int sentFiles, int accountedFiles, uint64_t accountedBytes) {
            bool last = false;
            int summaryFiles = 0, failures = 0;
            {
                std::lock_guard lock(m_sendMutex);
                q.bytesDone += job.plan.bytes - accountedBytes;
                q.filesDone += job.plan.files - accountedFiles;
                q.sessionFiles += sentFiles;
                q.sessionFailures += ok ? 0 : 1;
                last = q.pending.empty();
                summaryFiles = q.sessionFiles;
                failures = q.sessionFailures;
            }
            const int total = job.plan.files;
            const auto callback = job.progress;
            Post([callback, ok, why, sentFiles, total, last, summaryFiles, failures] {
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
            PostSendStatus(fingerprint, queue);
        };

        while (true)
        {
            std::shared_ptr<SendJob> job;
            {
                std::lock_guard lock(m_sendMutex);
                if (q.pending.empty())
                {
                    // Line empty: the next drop starts a fresh one.
                    q.running = false;
                    q.cancel = false;
                    q.filesDone = q.filesTotal = 0;
                    q.bytesDone = q.bytesTotal = 0;
                    q.sessionFiles = q.sessionFailures = 0;
                    q.current.clear();
                }
                else
                {
                    job = q.pending.front();
                    q.pending.pop_front();
                    q.current = job->label;
                }
            }
            if (!job)
            {
                break;
            }
            // When nothing can be done any more, the rest of the line fails the same way.
            auto failRest = [&](const std::string& why) {
                while (true)
                {
                    std::shared_ptr<SendJob> next;
                    {
                        std::lock_guard lock(m_sendMutex);
                        if (q.pending.empty())
                        {
                            break;
                        }
                        next = q.pending.front();
                        q.pending.pop_front();
                    }
                    endJob(*next, false, why, 0, 0, 0);
                }
            };
            if (cancelled())
            {
                endJob(*job, false, "The other computer went away.", 0, 0, 0);
                failRest("The other computer went away.");
                continue;
            }
            if (!channel && !connect())
            {
                endJob(*job, false, "Could not connect.", 0, 0, 0);
                failRest("Could not connect.");
                continue;
            }

            int sentFiles = 0, accountedFiles = 0;
            uint64_t accountedBytes = 0;
            bool failed = false;
            std::string why;
            for (const SendOp& op : job->plan.ops)
            {
                if (cancelled())
                {
                    why = "The other computer went away.";
                    failed = true;
                    break;
                }
                Fields reply;
                if (op.makeFolder)
                {
                    if (!channel->WriteFrame({"MKDIR", op.folder, op.name}) || !channel->ReadFrame(reply) || reply.empty() || reply[0] != "OK")
                    {
                        why = reply.size() > 1 ? reply[1] : "The other computer stopped answering.";
                        failed = true;
                        break;
                    }
                    continue;
                }
                {
                    std::lock_guard lock(m_sendMutex);
                    q.current = op.name;
                }
                report();
                const int fd = open(op.path.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
                struct stat info;
                if (fd < 0 || fstat(fd, &info) != 0 || !S_ISREG(info.st_mode) || static_cast<uint64_t>(info.st_size) != op.size)
                {
                    if (fd >= 0)
                    {
                        close(fd);
                    }
                    // Changed since it was planned: leave it out, keep going.
                    std::lock_guard lock(m_sendMutex);
                    q.bytesDone += op.size;
                    ++q.filesDone;
                    accountedBytes += op.size;
                    ++accountedFiles;
                    continue;
                }
                if (!channel->WriteFrame({"PUT", op.folder, op.name, std::to_string(op.size)}) || !channel->ReadFrame(reply) || reply.empty() ||
                    reply[0] != "OK")
                {
                    close(fd);
                    why = reply.size() > 1 ? reply[1] : "The other computer stopped answering.";
                    failed = true;
                    break;
                }
                uint64_t left = op.size;
                bool ok = true;
                while (ok && left > 0)
                {
                    if (cancelled())
                    {
                        ok = false;
                        why = "The other computer went away.";
                        break;
                    }
                    const ssize_t got = read(fd, buffer.data(), std::min<uint64_t>(left, buffer.size()));
                    if (got <= 0)
                    {
                        ok = false;
                        break;
                    }
                    ok = channel->WriteAll(buffer.data(), static_cast<size_t>(got));
                    left -= static_cast<uint64_t>(got);
                    {
                        std::lock_guard lock(m_sendMutex);
                        q.bytesDone += static_cast<uint64_t>(got);
                    }
                    accountedBytes += static_cast<uint64_t>(got);
                    report();
                }
                close(fd);
                if (!ok || !channel->ReadFrame(reply) || reply.empty() || reply[0] != "OK")
                {
                    if (why.empty())
                    {
                        why = reply.size() > 1 ? reply[1] : "The transfer was cut short.";
                    }
                    failed = true;
                    break;
                }
                {
                    std::lock_guard lock(m_sendMutex);
                    ++q.filesDone;
                }
                ++accountedFiles;
                ++sentFiles;
            }
            if (failed)
            {
                // The stream's state is unknown now: the next drop connects afresh.
                drop();
                endJob(*job, false, why, sentFiles, accountedFiles, accountedBytes);
                if (cancelled())
                {
                    failRest(why);
                }
                continue;
            }
            endJob(*job, true, job->plan.skipped > 0 ? std::to_string(job->plan.skipped) + " items were skipped" : "", sentFiles,
                accountedFiles, accountedBytes);
        }
        drop();
        PostSendStatus(fingerprint, queue);
    }
}
