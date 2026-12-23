#pragma once

// Detached generation jobs on this computer (see Generation.h for the verbs).
// Each lives in a folder of its own under the jobs folder, waits in line until
// there is room for it beside the jobs running (GenSlots.h: gen-jobs, the
// resources it needs, and who may pass whom), runs under a supervisor that is
// not Gibson's child (so an update or a crash of Gibson leaves it running), and
// is kept until it is fetched or removed. Attached jobs (GEN) take their slots
// here too, for as long as they run:
//
//   <id>/job.json    the GenJobRecord (written whole, then renamed into place)
//   <id>/spec.json, inputs/, out/   the worker's folder, as for GEN
//   <id>/log         the worker's stdout and stderr
//   <id>/pid         the supervisor's pid, which it writes first
//   <id>/status      the worker's exit code, once it has ended
//   <id>/cancelled   why it was stopped; <id>/timed-out: gen-timeout stopped it
//
// When Gibson starts, Start() reads them back: a job whose supervisor still
// runs is followed again (with the slots it held), one whose supervisor is
// gone gets its ending from what it left, and the line goes on in its order.
// A job an older Gibson took in says nothing of what it needs: it is taken to
// need every resource with a limit, so it runs alone as it would have there.
//
// Services its jobs declare (SERVICE lines; GenServices.h) are kept here too,
// in <jobs>/services.jsonl, beside the jobs: they hold slots as jobs do, and a
// thread of their own tries their ports.
//
// Thread-safe: handlers call it from their connections' threads. A thread of
// its own starts the jobs that fit, and each running job has a follower thread
// that launches it, follows its log (feeding its GenJobState on the board and
// the callbacks in GenSettings exactly as an attached job does) and notices
// when it ends.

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

        // Slots for an attached GEN that needs `needs`: taken only when it would
        // start now behind every waiting job (it does not wait). Its key (for
        // the board) and the slots it holds, or nullopt. EndAttached frees them.
        std::optional<std::string> BeginAttached(const std::vector<std::string>& needs, GenSlotMap& slots);
        void EndAttached(const std::string& key);

        // A job here (`key`: a detached job's id or an attached job's board key)
        // declared a service: it replaces one of that name, and holds the slots
        // it needs once that job has ended (GenServices.h). Ignored (and said in
        // the log) while detached jobs are off, or MaxGenServices are kept.
        void DeclareService(const std::string& key, const GenServiceDeclaration& service, const std::string& peer, const std::string& label);
        // The services kept here, in the order they were declared.
        std::vector<GenServiceRecord> Services() const;
        std::optional<GenServiceRecord> FindService(const std::string& name) const;
        // The slots of `resource` services hold (their jobs ended), which no job may take.
        int ServiceHeld(const std::string& resource) const;

        // What may run here, with what it offers now (GenSettings::capabilities).
        GenLimits Limits() const;
        // What is taken and free now, for GENCAPS and GENSTATUS (GenSlotsJson, GenSlotsText).
        std::string SlotsJson() const;
        std::string SlotsText() const;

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

        // Drops the oldest ended jobs past gen-jobs-kept (the Watch thread does, as it goes).
        void Trim();

        // Blocks until a job changed somehow or `ms` passed (for followers of a log).
        void WaitForChange(int ms) const;

    private:
        struct Entry
        {
            GenJobRecord record;
            // Running, but its supervisor is still to be started.
            bool launch{};
            // Running, and a follower thread has it.
            bool followed{};
            // A stop was asked: TERM went out, and when KILL follows.
            bool stopping{};
            bool signalled{};
            bool killed{};
            std::chrono::steady_clock::time_point killAt{};
        };

        void Run();
        void Scan();
        // Tries the services' ports until Stop().
        void Watch();
        // A follower: launches the job when it is new, then supervises it.
        void Follow(const std::string& id, bool launch);
        bool Launch(const std::string& id);
        void Supervise(const std::string& id);
        void Finish(const std::string& id, const GenJobEnd& end);
        void TellQueue() const;

        // With m_mutex held.
        void Save(const GenJobRecord& record) const;
        bool CanStart() const;
        std::vector<Entry*> Line();
        std::vector<std::vector<std::string>> LineNeeds() const;
        // The slots every running job (detached and attached) holds.
        std::vector<GenSlotMap> Held() const;
        // The slots the services whose job has ended hold; and those with the jobs'.
        std::vector<GenSlotMap> ServiceSlots() const;
        std::vector<GenSlotMap> AllHeld() const;
        bool JobRuns(const std::string& key) const;
        // The job `key` ended, holding `slots`: the services it declared take theirs over.
        // Whether any did.
        bool HandOver(const std::string& key, const GenSlotMap& slots);
        void TellServices() const;
        void SaveServices() const;
        std::string ServicesPath() const;
        int PositionOf(const std::string& id) const;
        int CountQueued() const;
        // Starts every waiting job that fits now (GenSlots.h); how many did.
        int StartWhatFits();
        void Promote(Entry& entry);
        GenJobListing ListingOf(const Entry& entry) const;

        const GenSettings& m_settings;
        const std::string m_folder;
        mutable std::mutex m_mutex;
        mutable std::condition_variable m_changed;
        std::map<std::string, Entry> m_jobs;
        uint64_t m_nextSeq{1};
        // Attached jobs running, by their board key: the slots each holds.
        std::map<std::string, GenSlotMap> m_attached;
        std::vector<GenServiceRecord> m_services;
        bool m_stop{};
        std::thread m_thread;
        std::thread m_watch;
        // A follower per running detached job; the ones that are done, to be joined.
        std::map<std::string, std::thread> m_followers;
        std::vector<std::string> m_followersDone;
    };
}
