#include "handlers/GenJobHandlers.h"

#include "GenJobs.h"
#include "Generation.h"
#include "handlers/GenHandler.h"
#include "ShareClock.h"

#include <fcntl.h>
#include <unistd.h>
#ifdef _WIN32
#include "WinPort.h"
#endif

#include <atomic>
#include <iostream>
#include <thread>
#include <vector>

namespace Gibson
{
    namespace
    {
        // How often a follower looks at the log for new lines (a job's change wakes it sooner).
        constexpr int FollowMs = 200;
        constexpr size_t ReadBytes = 16 * 1024;
        constexpr const char* BadRequest = "bad request";
        constexpr const char* NoSuchJob = "No such job on that computer.";
        constexpr const char* Removed = "The job was removed.";
        constexpr const char* Cancelled = "Cancelled.";

        bool Fail(Channel& channel, const std::string& why)
        {
            GenFrame frame;
            frame.kind = GenFrame::Kind::Fail;
            frame.text = why;
            return channel.WriteFrame(EncodeGenFrame(frame));
        }

        // How a job that has ended is told: DONE with the worker's code, or FAIL and why.
        bool SendEnding(Channel& channel, const GenJobRecord& job)
        {
            if (job.phase != GenJobPhase::Done)
            {
                return Fail(channel, job.outcome);
            }
            GenFrame done;
            done.kind = GenFrame::Kind::Done;
            done.exitCode = job.exitCode;
            return channel.WriteFrame(EncodeGenFrame(done));
        }

        // The other end going away (or saying anything at all) ends a follower.
        class HangUpWatch
        {
        public:
            explicit HangUpWatch(Channel& channel)
                : m_channel{channel}
                , m_thread{[this] {
                    Fields fields;
                    m_channel.ReadFrame(fields);
                    m_gone = true;
                }}
            {
            }
            ~HangUpWatch()
            {
                m_channel.Close();
                m_thread.join();
            }
            HangUpWatch(const HangUpWatch&) = delete;
            HangUpWatch& operator=(const HangUpWatch&) = delete;

            bool Gone() const { return m_gone; }
            void SetGone() { m_gone = true; }

        private:
            Channel& m_channel;
            std::atomic<bool> m_gone{false};
            std::thread m_thread;
        };
    }

    BulkNext GenStartHandler::Handle(BulkSession& session, const Fields& request)
    {
        // Whether jobs are on, and a worker set up, is the plugin's gate (GenPlugin).
        Channel& channel = session.channel;
        GenJobs& jobs = session.services.jobs;
        std::string error;
        std::optional<GenRequest> parsed = ParseGenStartRequest(request, error);
        const std::optional<std::vector<std::string>> needs = parsed ? GenJobNeeds(*parsed, jobs.Limits(), error) : std::nullopt;
        if (!parsed || !needs)
        {
            channel.WriteFrame({"ERR", error});
            return BulkNext::Continue;
        }
        parsed->needs = *needs;
        const std::optional<std::string> id = jobs.Create(session.peer, *parsed, error);
        if (!id)
        {
            channel.WriteFrame({"ERR", error});
            return BulkNext::Continue;
        }
        if (!channel.WriteFrame({"OK", *id}))
        {
            jobs.Discard(*id);
            return BulkNext::End;
        }
        std::string why;
        if (!ReceiveGenInputs(channel, jobs.InputsFolder(*id), parsed->inputs, why))
        {
            jobs.Discard(*id);
            if (!why.empty())
            {
                Fail(channel, why);
            }
            return BulkNext::End;
        }
        const int position = jobs.Enqueue(*id);
        std::cout << "gen: " << parsed->label << " for " << session.services.book.NameOf(session.peer) << " is job " << *id
                  << (position > 0 ? ", #" + std::to_string(position) + " in line" : std::string(", starting")) << std::endl;
        return channel.WriteFrame(EncodeGenStartReply({*id, position})) ? BulkNext::Continue : BulkNext::End;
    }

    BulkNext GenJobsHandler::Handle(BulkSession& session, const Fields&)
    {
        std::vector<GenJobListing> jobs = session.services.jobs.List();
        for (GenJobListing& job : jobs)
        {
            job.peerName = job.record.peer.empty() ? std::string() : session.services.book.NameOf(job.record.peer);
        }
        const bool attached = session.services.jobs.AttachedRunning();
        const double now = Now();
        session.channel.WriteFrame(EncodeGenStatusReply({GenJobsJson(jobs, attached, now), GenJobsText(jobs, attached, now)}));
        return BulkNext::Continue;
    }

    BulkNext GenAttachHandler::Handle(BulkSession& session, const Fields& request)
    {
        Channel& channel = session.channel;
        GenJobs& jobs = session.services.jobs;
        const std::optional<GenAttachRequest> parsed = ParseGenAttachRequest(request);
        if (!parsed)
        {
            channel.WriteFrame({"ERR", BadRequest});
            return BulkNext::Continue;
        }
        const std::optional<GenJobListing> found = jobs.Find(parsed->id);
        if (!found)
        {
            channel.WriteFrame({"ERR", NoSuchJob});
            return BulkNext::Continue;
        }
        if (!channel.WriteFrame(EncodeGenAttachReply({found->record.phase, found->position})))
        {
            return BulkNext::End;
        }
        // A queued job may wait for hours before its first line; the keepalive ends dead links.
        channel.SetIdleForever();
        HangUpWatch watch(channel);

        // The log is read on its own, from the start: the job does not know who follows it.
        const std::string logPath = jobs.LogPath(parsed->id);
        int fd = -1;
        uint64_t seen = 0;
        LineSplitter lines;
        std::vector<char> buffer(ReadBytes);
        auto send = [&](std::string line) {
            // As with GEN, which worker has it is for the figures, not the log.
            if (watch.Gone() || ParseGenWorkerLine(line) || seen++ < parsed->from)
            {
                return;
            }
            GenFrame frame;
            frame.kind = GenFrame::Kind::Log;
            frame.text = std::move(line);
            if (!channel.WriteFrame(EncodeGenFrame(frame)))
            {
                watch.SetGone();
            }
        };
        auto readLog = [&] {
            if (fd < 0)
            {
                fd = open(logPath.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
            }
            ssize_t got = 0;
            while (fd >= 0 && !watch.Gone() && (got = read(fd, buffer.data(), buffer.size())) > 0)
            {
                lines.Feed(std::string_view(buffer.data(), static_cast<size_t>(got)), send);
            }
        };
        while (!watch.Gone())
        {
            const std::optional<GenJobListing> now = jobs.Find(parsed->id);
            if (!now)
            {
                Fail(channel, Removed);
                break;
            }
            readLog();
            if (GenJobEnded(now->record.phase))
            {
                // It ended before this read: the log is whole now.
                readLog();
                lines.Flush(send);
                if (!watch.Gone())
                {
                    SendEnding(channel, now->record);
                }
                break;
            }
            jobs.WaitForChange(FollowMs);
        }
        if (fd >= 0)
        {
            close(fd);
        }
        return BulkNext::End;
    }

    BulkNext GenFetchHandler::Handle(BulkSession& session, const Fields& request)
    {
        Channel& channel = session.channel;
        GenJobs& jobs = session.services.jobs;
        const std::optional<GenFetchRequest> parsed = ParseGenFetchRequest(request);
        if (!parsed)
        {
            channel.WriteFrame({"ERR", BadRequest});
            return BulkNext::Continue;
        }
        const std::optional<GenJobListing> found = jobs.Find(parsed->id);
        if (!found)
        {
            channel.WriteFrame({"ERR", NoSuchJob});
            return BulkNext::Continue;
        }
        if (!GenJobEnded(found->record.phase))
        {
            const std::string why = found->record.phase == GenJobPhase::Queued ? "That job is still waiting its turn." : "That job is still running.";
            channel.WriteFrame({"ERR", why});
            return BulkNext::Continue;
        }
        if (!channel.WriteFrame({"OK"}))
        {
            return BulkNext::End;
        }
        // A big file may take a while; the keepalive ends dead links.
        channel.SetIdleForever();
        const std::string out = jobs.OutFolder(parsed->id);
        std::vector<GenOutput> outputs;
        std::string error;
        if (!ListGenOutputs(out, outputs, error))
        {
            Fail(channel, error);
            return BulkNext::End;
        }
        for (const GenOutput& output : outputs)
        {
            if (!SendGenFile(channel, out + "/" + output.name, output.name, output.size))
            {
                return BulkNext::End;
            }
        }
        if (parsed->remove)
        {
            // Gone before the last word, as with GEN: a caller that has it knows nothing is left there.
            jobs.Remove(parsed->id, error);
        }
        SendEnding(channel, found->record);
        return BulkNext::End;
    }

    BulkNext GenCancelHandler::Handle(BulkSession& session, const Fields& request)
    {
        const std::optional<std::string> id = ParseGenJobIdRequest(request, "GENCANCEL");
        std::string error = BadRequest;
        const std::optional<GenJobPhase> phase = id ? session.services.jobs.Cancel(*id, Cancelled, error) : std::nullopt;
        if (!phase)
        {
            session.channel.WriteFrame({"ERR", error});
            return BulkNext::Continue;
        }
        session.channel.WriteFrame(EncodeGenAttachReply({*phase, 0}));
        return BulkNext::Continue;
    }

    BulkNext GenRemoveHandler::Handle(BulkSession& session, const Fields& request)
    {
        const std::optional<std::string> id = ParseGenJobIdRequest(request, "GENREMOVE");
        std::string error = BadRequest;
        if (!id || !session.services.jobs.Remove(*id, error))
        {
            session.channel.WriteFrame({"ERR", error});
            return BulkNext::Continue;
        }
        session.channel.WriteFrame({"OK"});
        return BulkNext::Continue;
    }
}
