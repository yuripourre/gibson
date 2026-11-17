#pragma once

// Detached generation jobs on this computer (see Generation.h for the verbs).
// Each lives in a folder of its own under the jobs folder, runs one at a time
// in the order they came, under a supervisor that is not Gibson's child (so an
// update or a crash of Gibson leaves it running), and is kept until it is
// fetched or removed:
//
//   <id>/job.json    the GenJobRecord (written whole, then renamed into place)
//   <id>/spec.json, inputs/, out/   the worker's folder, as for GEN
//   <id>/log         the worker's stdout and stderr
//   <id>/pid         the supervisor's pid, which it writes first
//   <id>/status      the worker's exit code, once it has ended
//   <id>/cancelled   why it was stopped; <id>/timed-out: gen-timeout stopped it
//
// When Gibson starts, Start() reads them back: a job whose supervisor still
// runs is followed again, one whose supervisor is gone gets its ending from
// what it left, and the line goes on in its order.
//
// Thread-safe: handlers call it from their connections' threads. A thread of
// its own launches the next job, follows the running one's log (feeding the
// GenJobState and the callbacks in GenSettings exactly as an attached job
// does) and notices when it ends.

#include "Generation.h"

#include <chrono>
#include <condition_variable>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace Gibson
{
    class GenJobs
    {
    public:
        // `settings` outlives this (the service's). An empty `folder`: detached jobs are off.
        GenJobs(const GenSettings& settings, std::string folder);
        ~GenJobs();
        GenJobs(const GenJobs&) = delete;
        GenJobs& operator=(const GenJobs&) = delete;

        // Reads the jobs folder back, then starts the thread that runs them.
        void Start();
        // Ends that thread. A running job goes on; the next Start() follows it again.
        void Stop();

        // The one job slot, for an attached GEN: taken only when nothing runs
        // and nothing waits (so the line keeps its order). EndAttached frees it.
        bool BeginAttached();
        void EndAttached();

        // A new job from `peer`, its inputs still to come into Folder(id)/inputs:
        // its id, or nullopt and why (detached jobs are off, too many are kept,
        // no folder could be made).
        std::optional<std::string> Create(const std::string& peer, const GenRequest& request, std::string& error);
        // Its inputs did not all come: it is gone.
        void Discard(const std::string& id);
        // Its inputs came: in line. 0 when it starts at once, otherwise its place (1: next).
        int Enqueue(const std::string& id);

        std::string Folder(const std::string& id) const;
        std::string InputsFolder(const std::string& id) const;
        std::string OutFolder(const std::string& id) const;
        std::string LogPath(const std::string& id) const;
        // A job that has fully arrived (the running one with its latest progress); nullopt otherwise.
        std::optional<GenJobListing> Find(const std::string& id) const;
        // Every job that has fully arrived: the running one, the line in order, then the rest oldest first.
        std::vector<GenJobListing> List() const;
        bool AttachedRunning() const;
        int Queued() const;

        // A queued job leaves the line; a running one is stopped (TERM to its
        // group, KILL a few seconds later), waiting a little for it to end. The
        // state it is in afterwards, or nullopt and why (no such job, ended already).
        std::optional<GenJobPhase> Cancel(const std::string& id, const std::string& reason, std::string& error);
        // A job that has ended, folder and all. False and why otherwise.
        bool Remove(const std::string& id, std::string& error);

        // Blocks until a job changed somehow or `ms` passed (for followers of a log).
        void WaitForChange(int ms) const;

    private:
        struct Entry
        {
            GenJobRecord record;
            // Running, but its supervisor is still to be started.
            bool launch{};
            // A stop was asked: TERM went out, and when KILL follows.
            bool stopping{};
            bool signalled{};
            bool killed{};
            std::chrono::steady_clock::time_point killAt{};
        };

        void Run();
        void Scan();
        bool Launch(const std::string& id);
        void Supervise(const std::string& id);
        void Finish(const std::string& id, const GenJobEnd& end);
        void TellQueue(int queued) const;

        // With m_mutex held.
        void Save(const GenJobRecord& record) const;
        bool CanStart() const;
        Entry* Running();
        std::vector<Entry*> Line();
        int PositionOf(const std::string& id) const;
        int CountQueued() const;
        void Promote(Entry& entry);
        GenJobListing ListingOf(const Entry& entry) const;

        const GenSettings& m_settings;
        const std::string m_folder;
        mutable std::mutex m_mutex;
        mutable std::condition_variable m_changed;
        std::map<std::string, Entry> m_jobs;
        uint64_t m_nextSeq{1};
        bool m_attached{};
        bool m_stop{};
        std::thread m_thread;
    };
}
