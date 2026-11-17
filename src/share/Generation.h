#pragma once

// Generating assets on another computer: a program there (the worker named by
// `gen-command`) runs a job and its files come back. As pure encode and parse
// functions (no network), and the asking end of the stream.
//
//   request   GENCAPS                                   reply OK <caps-json-hex>, or ERR <why>
//   request   GENSTATUS                                 reply OK <status-json-hex> <summary-text-hex>, or ERR <why>
//   request   GEN <label-hex> <spec-json-hex> <inputs>  reply OK, or ERR <why>
//   to them   FILE <name-hex> <size> + raw bytes (each input), CANCEL
//   to us     LOG <line-hex>, then FILE <name-hex> <size> + raw bytes (each file in out/),
//             and DONE <exit-code>; or FAIL <why-hex> instead
//
// Text is hex because a frame's fields have no newlines.
//
// A worker reports progress with stderr lines `PROGRESS <0..1> <message>`. They
// travel as LOG lines like any other, and the computer running the job also
// keeps the latest one (GenJobState) for GENSTATUS, its own notification and
// the GENJOB control frame its watchers get:
//
//   control   GENJOB <running 0|1> <label-hex> <permille, -1: none> <message-hex> <elapsed-seconds> [<worker-hex>] [<queued>]
//
// Its workers (`<gen-command> workers`, one `name TAB ready TAB reason TAB kinds`
// line each) go to watchers too; the worker that has a job says so first with a
// stderr line `WORKER <name>`, which is kept and not passed on as a LOG line:
//
//   control   WORKERS <count> then <name-hex> <ready 0|1> <reason-hex> <kinds-hex> for each
//
// Detached jobs (GenJobs) are the same jobs, but each lives in a folder of its
// own that outlasts the connection and this Gibson (an update, a crash): the
// caller may go away and come back for the result. While a job runs here
// (attached or detached) new detached jobs wait in line, first come first
// served; an attached GEN is still refused while anything runs or waits. A
// finished job's files and log stay until they are fetched with remove=1 or
// removed. Any paired computer may list, follow, fetch, cancel or remove any job.
//
//   request   GENSTART <label-hex> <spec-json-hex> <inputs>  reply OK <id>, or ERR <why>
//   to them   FILE <name-hex> <size> + raw bytes (each input), or CANCEL
//   to us     STARTED <id>, or QUEUED <id> <position> (1: next); or FAIL <why-hex>
//   request   GENJOBS                                        reply OK <jobs-json-hex> <summary-text-hex>
//   request   GENATTACH <id> <from-line>                     reply OK <state> <position, 0: not queued>, or ERR <why>
//   to us     LOG <line-hex> for each log line from <from-line> on (0: the first), live
//             until the job ends, then DONE <exit-code> or FAIL <why-hex>
//   request   GENFETCH <id> <remove 0|1>                     reply OK, or ERR <why> (no such job, not ended yet)
//   to us     FILE <name-hex> <size> + raw bytes (each file in out/), then DONE <exit-code> or FAIL <why-hex>
//   request   GENCANCEL <id>                                 reply OK <state>, or ERR <why>
//   request   GENREMOVE <id>                                 reply OK, or ERR <why>
//
// <id> is ValidGenJobId; <state> is queued, running, done (the worker exited:
// DONE with its code), failed or cancelled (FAIL with why). A job's log holds
// the worker's stdout and stderr; lines are counted as GENATTACH sends them
// (WORKER lines are left out). Dropping a GENATTACH connection never touches
// the job; GENFETCH with remove=1 removes the job before its DONE or FAIL, as
// GEN does. GENCANCEL keeps a running job's files; GENREMOVE refuses a job
// that has not ended. Older Gibsons answer these with ERR unknown request.
//
// Fields past the ones listed are ignored, so later versions can add some.

#include "Channel.h"
#include "Peer.h"
#include "Wire.h"

#include <atomic>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Gibson
{
    // The spec and the caps travel hex-encoded in one frame, so each is at most
    // half of it (less room for the other fields).
    constexpr size_t MaxGenSpecBytes = 500 * 1024;
    constexpr size_t MaxGenCapsBytes = 500 * 1024;
    constexpr size_t MaxGenLabelBytes = 128;
    constexpr size_t MaxGenLogLineBytes = 8 * 1024;
    constexpr size_t MaxGenReasonBytes = 4 * 1024;
    constexpr uint64_t MaxGenInputBytes = 2ull * 1024 * 1024 * 1024;
    constexpr uint64_t MaxGenOutputBytes = 8ull * 1024 * 1024 * 1024;
    // Files each way, so a listing or a loop of tiny files stays bounded.
    constexpr int MaxGenFiles = 256;
    constexpr int DefaultGenTimeoutSeconds = 3600;
    constexpr int MaxGenExitCode = 255;
    // Detached jobs a computer keeps at once (waiting, running and finished but not yet fetched).
    constexpr int MaxGenJobsKept = 100;

    struct GenRequest
    {
        // Shown to the other computer's user ("Generating <label> for <computer>").
        std::string label;
        // spec.json, as it is written into the job folder.
        std::string spec;
        // How many FILE frames follow the OK.
        int inputs{};
    };

    // A name in a job folder: one plain file name (see ValidFileName: no slash,
    // not empty, no leading dot or control characters, at most 255 bytes).
    bool ValidGenName(std::string_view name);

    Fields EncodeGenRequest(const GenRequest& request);
    // Nullopt (and why, as the caller is told) for a request that cannot be taken.
    std::optional<GenRequest> ParseGenRequest(const Fields& fields, std::string& error);
    // The same request as GENSTART: a detached job.
    Fields EncodeGenStartRequest(const GenRequest& request);
    std::optional<GenRequest> ParseGenStartRequest(const Fields& fields, std::string& error);

    Fields EncodeGenCapsReply(const std::string& caps);
    std::optional<std::string> ParseGenCapsReply(const Fields& reply);

    // A frame of the stream after the OK, from either side.
    struct GenFrame
    {
        enum class Kind
        {
            File,
            Log,
            Cancel,
            Done,
            Fail,
        };
        Kind kind{Kind::Fail};
        // The file's name, the log line, or why it failed.
        std::string text;
        // File: the bytes that follow the frame.
        uint64_t size{};
        int exitCode{};
    };

    Fields EncodeGenFrame(const GenFrame& frame);
    // Nullopt for anything else, a bad name, or a size past MaxGenOutputBytes.
    // Log lines and reasons are made safe to show.
    std::optional<GenFrame> ParseGenFrame(const Fields& fields);

    // The script the worker runs as, in the user's shell: `command verb arg`,
    // with what it writes on fd 3 and 4 as its stdout and stderr, so whatever
    // the shell's own startup files print is not mistaken for the worker's.
    std::string GenWorkerScript(const std::string& command, const std::string& verb, const std::string& argument);
    // The argv that runs `script` in `shell` as a login shell with the rc files read.
    std::vector<std::string> GenWorkerArgv(const std::string& shell, const std::string& script);

    // Bytes as they come from a pipe, in lines: split on \n and \r (a progress
    // bar redraws with \r), empty lines dropped, long ones cut at MaxGenLogLineBytes.
    class LineSplitter
    {
    public:
        void Feed(std::string_view bytes, const std::function<void(std::string)>& line);
        // What is left without an end of line.
        void Flush(const std::function<void(std::string)>& line);

    private:
        std::string m_pending;
    };

    // A file a job made, ready to send.
    struct GenOutput
    {
        std::string name;
        uint64_t size{};
    };

    // The plain files directly in `folder` with valid names, sorted by name;
    // links, folders and anything else are left out. False (and `error`) when
    // they add up to more than MaxGenOutputBytes or MaxGenFiles.
    bool ListGenOutputs(const std::string& folder, std::vector<GenOutput>& outputs, std::string& error);

    // Removes `path` and everything under it, without following links.
    void RemoveTree(const std::string& path);

    // Reads the `count` inputs a caller sends after the OK into `folder`. False,
    // with what to answer in `why` (empty when the connection is simply gone).
    bool ReceiveGenInputs(Channel& channel, const std::string& folder, int count, std::string& why);

    // Sends a FILE frame and the bytes of `path` (opened without following links).
    bool SendGenFile(Channel& channel, const std::string& path, const std::string& name, uint64_t size);
    // Reads `size` raw bytes into a new file `path` (mode 0600); false when the
    // stream broke or the file could not be written (the stream is then out of step).
    bool ReceiveGenFile(Channel& channel, const std::string& path, uint64_t size, std::string& error);

    // How a job ended, from the asking side.
    struct GenOutcome
    {
        // DONE came: `exitCode` is the worker's.
        bool done{};
        int exitCode{};
        // Otherwise why it could not run or did not finish.
        std::string error;
        // Names of the files written into the out folder.
        std::vector<std::string> files;
    };

    // Where a detached job stands.
    enum class GenJobPhase
    {
        // Its inputs are still coming (not listed; gone if they never all do).
        Receiving,
        Queued,
        Running,
        // The worker exited, with any code.
        Done,
        // It could not run, ran out of time, or stopped without an exit code.
        Failed,
        Cancelled,
    };
    std::string_view GenJobPhaseName(GenJobPhase phase);
    std::optional<GenJobPhase> ParseGenJobPhase(std::string_view name);
    inline bool GenJobEnded(GenJobPhase phase)
    {
        return phase == GenJobPhase::Done || phase == GenJobPhase::Failed || phase == GenJobPhase::Cancelled;
    }

    // A detached job's id: 8 to 32 of [0-9a-z], which is also its folder's name.
    bool ValidGenJobId(std::string_view id);
    // A new random one (12 characters).
    std::string NewGenJobId();

    // One detached job, as its job.json keeps it. Times are seconds since the epoch, 0: not yet.
    struct GenJobRecord
    {
        std::string id;
        std::string label;
        // The fingerprint of the computer that sent it.
        std::string peer;
        GenJobPhase phase{GenJobPhase::Queued};
        // Its place in line among all jobs here: lower goes first.
        uint64_t seq{};
        double sentAt{};
        double startedAt{};
        double endedAt{};
        // The worker's exit code; -1: none.
        int exitCode{-1};
        // How it ended, as GEN's callers and the notification say it ("exit 0", "Cancelled."...).
        std::string outcome;
        std::string worker;
        // The latest PROGRESS line; negative: none.
        float progress{-1};
        std::string message;
        // The supervisor while it runs: its pid (also its process group), when
        // it started (clock ticks since boot, /proc/<pid>/stat) and that boot
        // (/proc/sys/kernel/random/boot_id), so a reused pid is not taken for it.
        int pid{};
        uint64_t pidStart{};
        std::string boot;

        bool operator==(const GenJobRecord&) const = default;
    };
    std::string EncodeGenJobRecord(const GenJobRecord& record);
    // Nullopt for anything that is not a job of ours (a bad id, an unknown state).
    std::optional<GenJobRecord> ParseGenJobRecord(std::string_view json);

    // A job as GENJOBS lists it.
    struct GenJobListing
    {
        GenJobRecord record;
        // Queued: its place in line (1: next); otherwise 0.
        int position{};
        // The sending computer's name.
        std::string peerName;
    };
    // GENJOBS's JSON: {"attached" (an attached job runs), "jobs": [{"id", "label",
    // "for", "peer", "state", "position" (null unless queued), "sent" (seconds
    // ago), "ran" (seconds it has run, null before it starts), "ended" (seconds
    // ago, null), "progress" (null: none), "message", "exitCode" (null), "outcome",
    // "worker"}]}, in line order then oldest first.
    std::string GenJobsJson(const std::vector<GenJobListing>& jobs, bool attached, double now);
    // The same for people, one line each: "<id>  queued  #1 · fire wall for laptop · sent 2m ago".
    std::string GenJobsText(const std::vector<GenJobListing>& jobs, bool attached, double now);

    // GENSTART's last word: where the job went. `position` 0: it started.
    struct GenStartReply
    {
        std::string id;
        int position{};
    };
    Fields EncodeGenStartReply(const GenStartReply& reply);
    std::optional<GenStartReply> ParseGenStartReply(const Fields& reply);

    // GENATTACH <id> <from-line>, and GENFETCH <id> <remove>.
    struct GenAttachRequest
    {
        std::string id;
        uint64_t from{};
    };
    Fields EncodeGenAttachRequest(const GenAttachRequest& request);
    std::optional<GenAttachRequest> ParseGenAttachRequest(const Fields& fields);
    struct GenFetchRequest
    {
        std::string id;
        bool remove{};
    };
    Fields EncodeGenFetchRequest(const GenFetchRequest& request);
    std::optional<GenFetchRequest> ParseGenFetchRequest(const Fields& fields);
    // GENCANCEL <id> and GENREMOVE <id>: the id, when `fields` is `verb` with a valid one.
    std::optional<std::string> ParseGenJobIdRequest(const Fields& fields, std::string_view verb);

    // OK <state> <position>: GENATTACH's answer (and GENCANCEL's, without the position).
    struct GenAttachReply
    {
        GenJobPhase phase{GenJobPhase::Queued};
        int position{};
    };
    Fields EncodeGenAttachReply(const GenAttachReply& reply);
    std::optional<GenAttachReply> ParseGenAttachReply(const Fields& reply);

    // What a detached job's supervisor left behind when it is gone.
    struct GenJobTrace
    {
        // The `cancelled` marker, and the reason it holds.
        bool cancelled{};
        std::string cancelReason;
        // The `timed-out` marker the supervisor's watchdog leaves.
        bool timedOut{};
        // The worker's exit code from `status`.
        std::optional<int> status;
    };
    struct GenJobEnd
    {
        GenJobPhase phase{GenJobPhase::Failed};
        int exitCode{-1};
        std::string outcome;
    };
    // How it ended. `watched`: this Gibson was there when it did (otherwise it
    // ended while Gibson was away, an update or a restart).
    GenJobEnd DecideGenJobEnd(const GenJobTrace& trace, int timeoutSeconds, bool watched);

    // From a /proc/<pid>/stat line: its state letter and start time (field 22); nullopt when unreadable.
    struct ProcStat
    {
        char state{};
        uint64_t start{};
    };
    std::optional<ProcStat> ParseProcStat(std::string_view text);

    // The /bin/sh script that supervises one detached job, run in its folder as
    // `sh -c <script> gibson-job <timeout-seconds> <shell> <worker-script>`: it
    // writes its pid to `pid`, runs the worker script (GenWorkerScript) with fd
    // 3 and 4 appended to `log`, stops the whole group after the timeout
    // (leaving `timed-out`), and writes the exit code to `status`. It is the
    // leader of its own process group, which a cancel signals.
    std::string GenSupervisorScript();
    std::vector<std::string> GenSupervisorArgv(int timeoutSeconds, const std::string& shell, const std::string& workerScript);

    // How GENSTART went, from the asking side.
    struct GenStartOutcome
    {
        bool ok{};
        std::string id;
        // 0: started; otherwise its place in line.
        int position{};
        std::string error;
    };

    // The asking end of one job on a connected channel. Run() (or Start,
    // Attach, Fetch) is used from one thread; Cancel() may come from any other.
    class GenJob
    {
    public:
        explicit GenJob(Channel& channel)
            : m_channel{channel}
        {
        }

        // Sends the request and `inputs` (paths; each goes by its base name),
        // then reads log lines (to `log`) and files (into `outFolder`) until the
        // job ends.
        GenOutcome Run(const GenRequest& request, const std::vector<std::string>& inputs, const std::string& outFolder,
            const std::function<void(const std::string&)>& log);

        // GENSTART: sends the request and the inputs; the job then runs there on its own.
        GenStartOutcome Start(const GenRequest& request, const std::vector<std::string>& inputs);
        // GENATTACH: the job's log from line `from` (to `log`) until it ends;
        // `opened` hears where it stood first. done and its exit code, or why it failed.
        GenOutcome Attach(const std::string& id, uint64_t from, const std::function<void(const GenAttachReply&)>& opened,
            const std::function<void(const std::string&)>& log);
        // GENFETCH: the files a job that has ended made, into `outFolder`; with
        // `remove`, it is gone there once they all came.
        GenOutcome Fetch(const std::string& id, bool remove, const std::string& outFolder);

        // Asks the other end to stop the worker; it answers FAIL. While the inputs
        // are still going out, the connection is dropped instead (which stops it too).
        void Cancel();

    private:
        bool SendInputs(const std::vector<std::string>& inputs, std::string& error);
        // LOG, FILE (into `outFolder`) and the closing DONE or FAIL.
        void Receive(const std::string& outFolder, const std::function<void(const std::string&)>& log, GenOutcome& outcome);

        Channel& m_channel;
        std::atomic<bool> m_cancel{false};
        // Held while the inputs go out, so CANCEL never lands inside a file's bytes.
        std::mutex m_sending;
        bool m_sent{false};
    };

    // A worker's `PROGRESS <fraction> <message>` line: the fraction clamped to
    // 0..1, the message made safe to show; nullopt for any other line.
    struct GenProgress
    {
        float fraction{};
        std::string message;
    };
    std::optional<GenProgress> ParseGenProgressLine(std::string_view line);

    // Workers a computer tells about, and how long their names and texts may be.
    constexpr size_t MaxGenWorkers = 16;
    constexpr size_t MaxGenWorkerNameBytes = 64;
    constexpr size_t MaxGenWorkerTextBytes = 300;
    // A worker's name: 1-64 of [A-Za-z0-9._-], not starting with a dot.
    bool ValidGenWorkerName(std::string_view name);
    // `WORKER <name>`: the worker's name; nullopt for any other line or a bad name.
    std::optional<std::string> ParseGenWorkerLine(std::string_view line);
    // What `<gen-command> workers` printed; bad lines are skipped, at most MaxGenWorkers kept.
    std::vector<PeerWorker> ParseGenWorkerList(std::string_view text);
    Fields EncodeGenWorkers(const std::vector<PeerWorker>& workers);
    std::optional<std::vector<PeerWorker>> ParseGenWorkers(const Fields& frame);

    // The job log lines GENSTATUS keeps, and how long each may be.
    constexpr size_t MaxGenStatusLines = 20;
    constexpr size_t MaxGenStatusLineBytes = 512;

    // What this computer's job is doing, as GENSTATUS reports it. Times are
    // seconds since the epoch.
    struct GenJobSnapshot
    {
        bool running{};
        // The asking computer's fingerprint, and the job's label.
        std::string peer;
        std::string label;
        // The worker that has it, once it said (WORKER).
        std::string worker;
        // A detached job's id; empty for an attached one.
        std::string id;
        double startedAt{};
        // From the latest PROGRESS line; negative while there has been none.
        float progress{-1};
        std::string message;
        // The last log lines, oldest first.
        std::vector<std::string> lines;
        // The job before (or the one that just ended): label, how it went, when.
        std::string lastLabel;
        std::string lastOutcome;
        double lastEndedAt{};
        // Detached jobs waiting their turn (filled in by GENSTATUS, not kept here).
        int queued{};
    };

    // The running job's state, shared by the GEN handler (which feeds it from
    // the worker's thread) and GENSTATUS (any connection's thread).
    class GenJobState
    {
    public:
        // `id`: a detached job's; `startedAt` may be in the past (a job that ran on while Gibson was away).
        void Start(const std::string& peer, const std::string& label, double startedAt, const std::string& id = {});
        // One log line; the progress when it was a PROGRESS line. A WORKER line
        // only records the worker (see Worker()) and is not kept as a line.
        std::optional<GenProgress> Line(std::string_view line);
        void End(const std::string& outcome, double now);
        GenJobSnapshot Snapshot() const;
        // This computer's user asked to stop the running job (any thread);
        // false when none runs. The GEN handler sees it and stops the worker.
        bool RequestStop();
        bool StopRequested() const { return m_stop; }

    private:
        std::atomic<bool> m_stop{false};
        mutable std::mutex m_mutex;
        GenJobSnapshot m_job;
        std::deque<std::string> m_lines;
    };

    // GENSTATUS's JSON: {"running", "label", "for" (the asking computer's name),
    // "job" (a detached job's id), "elapsed", "progress" (null: none), "message",
    // "remaining" (seconds, null until there is progress), "lines", "queued"
    // (detached jobs waiting, when any), "last": {"label", "outcome", "ago"}}.
    std::string GenStatusJson(const GenJobSnapshot& job, const std::string& peerName, double now);
    // The same for people: "lifter-v3 for laptop: 42% · step 25000/60000 ·
    // running 12m, about 16m left", the last log lines, or "Idle (last: ...)".
    std::string GenStatusText(const GenJobSnapshot& job, const std::string& peerName, double now);
    struct GenStatusReply
    {
        std::string json;
        std::string text;
    };
    Fields EncodeGenStatusReply(const GenStatusReply& reply);
    std::optional<GenStatusReply> ParseGenStatusReply(const Fields& reply);

    // The small requests on detached jobs, on a connected channel: GENJOBS's
    // answer (in GENSTATUS's shape, OK <json-hex> <text-hex>), GENCANCEL's (the state after), GENREMOVE's. False and why otherwise
    // (an older Gibson is said to be one).
    bool AskGenJobs(Channel& channel, GenStatusReply& reply, std::string& error);
    std::optional<GenJobPhase> CancelGenJob(Channel& channel, const std::string& id, std::string& error);
    bool RemoveGenJob(Channel& channel, const std::string& id, std::string& error);
    // The caller-facing text of an ERR reply: an older Gibson's "unknown request" said plainly.
    std::string GenReplyError(const Fields& reply);

    // The GENJOB control frame (see the top), and back; nullopt for a bad one.
    Fields EncodeGenJob(const PeerGenJob& job);
    std::optional<PeerGenJob> ParseGenJob(const Fields& frame);

    // What runs jobs on this computer, and what to tell the user about them.
    struct GenSettings
    {
        // Whether paired computers may run jobs here at all (`generate`).
        bool enabled{};
        // The worker (`gen-command`); empty: none is set up.
        std::string command;
        int timeoutSeconds{DefaultGenTimeoutSeconds};
        // Where job folders are made (~/.cache/gibson/gen).
        std::string folder;
        // A job started and ended (worker threads): who, its label, and how it went.
        std::function<void(const std::string& peer, const std::string& label)> started;
        std::function<void(const std::string& peer, const std::string& label, const std::string& outcome)> ended;
        // The worker printed a PROGRESS line (a worker thread).
        std::function<void(const std::string& peer, const std::string& label, const GenProgress& progress)> progressed;
        // The worker that has the job said its name (a worker thread).
        std::function<void(const std::string& peer, const std::string& label, const std::string& worker)> workerNamed;
        // How many detached jobs wait their turn, each time it changes (any thread).
        std::function<void(int queued)> queueChanged;
        // The running job (attached or detached), for GENSTATUS.
        std::shared_ptr<GenJobState> job{std::make_shared<GenJobState>()};
    };
}
