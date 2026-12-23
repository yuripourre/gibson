#pragma once

// Generating assets on another computer: a program there (the worker named by
// `gen-command`) runs a job and its files come back. As pure encode and parse
// functions (no network), and the asking end of the stream.
//
//   request   GENCAPS                                   reply OK <caps-json-hex>, or ERR <why>
//   request   GENSTATUS                                 reply OK <status-json-hex> <summary-text-hex>, or ERR <why>
//   request   GEN <label-hex> <spec-json-hex> <inputs> [<needs>]  reply OK, or ERR <why>
//   to them   FILE <name-hex> <size> + raw bytes (each input), CANCEL
//   to us     LOG <line-hex>, then FILE <name-hex> <size> + raw bytes (each file in out/),
//             and DONE <exit-code>; or FAIL <why-hex> instead
//
// An input's name is a plain file name; an output's may be a path under out/
// ("plots/fit.png", ValidGenOutputName), so files a job puts in subfolders come
// back in the same folders. An older Gibson takes plain names only, and gives up
// on a job whose out/ has subfolders.
//
// Text is hex because a frame's fields have no newlines.
//
// A computer may run several jobs at once (gen-jobs, [gen-resources]; see
// GenSlots.h for what a job needs and who goes first). <needs> is what the job
// needs, "gpu,cpu" (GenSlots: ParseGenNeeds), sent only when it names some;
// the server adds the spec's own "needs". An older Gibson knows only the
// four-field GEN and GENSTART and answers the five-field ones with ERR
// unknown request: the asking end then sends them again without <needs>
// (that computer runs one job at a time anyway). GENCAPS's caps get the
// computer's "slots" (GenSlotsJson) added to the worker's JSON object.
//
// A job may also require capabilities the computer offers ([gen-capabilities];
// GenSlots.h): GEN and GENSTART then take a sixth field, <requires>
// ("blender,comfyui"), with <needs> "-" when the job names none. The server
// adds the spec's own "requires", and refuses the job at once when it does not
// offer one of them. A Gibson from before capabilities answers the six-field
// request with ERR unknown request: the asking end says so and does not send it
// again without them. gibson-gen does not send it there at all:
// such a computer reports no "capabilities" under "slots".
//
// A worker reports progress with stderr lines `PROGRESS <0..1> <message>`. They
// travel as LOG lines like any other, and the computer running the job also
// keeps the latest one (GenJobState) for GENSTATUS, its own notification and
// the GENJOB control frame its watchers get:
//
//   control   GENJOB <running 0|1> <label-hex> <permille, -1: none> <message-hex> <elapsed-seconds> [<worker-hex>] [<queued>]
//             [<jobs-limit> <more> then <label-hex> <permille> <message-hex> <elapsed-seconds> <worker-hex> for each]
//             [<gpu: a 0 or 1 for each job, the first's first> <gpu-slots>]
//             [Q <running-ids, comma-separated, "-" when none> <waiting>
//              then <label-hex> <id or "-"> <kind> for each waiting job]
//             kind is y, g (needs a GPU), c (Gibson's own, usually the update) or cg.
//
// The first job is the one that has run longest; the jobs it runs beside it
// follow as <more> groups of five, with how many it runs at once. An older
// Gibson reads the first job only, and sends no more than eight fields.
//
// Its workers (`<gen-command> workers`, one `name TAB ready TAB reason TAB kinds`
// line each) go to watchers too; the worker that has a job says so first with a
// stderr line `WORKER <name>`, which is kept and not passed on as a LOG line:
//
//   control   WORKERS <count> then <name-hex> <ready 0|1> <reason-hex> <kinds-hex> for each
//
// Detached jobs (GenJobs) are the same jobs, but each lives in a folder of its
// own that outlasts the connection and this Gibson (an update, a crash): the
// caller may go away and come back for the result. When there is no room for
// it here (see GenSlots.h) a new detached job waits in line; an attached GEN
// is refused with "Busy with another job." when it would have to wait. A
// finished job's files and log stay until they are fetched with remove=1 or
// removed. Any paired computer may list, follow, fetch, cancel or remove any job.
//
//   request   GENSTART <label-hex> <spec-json-hex> <inputs> [<needs>]  reply OK <id>, or ERR <why>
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
#include "GenServices.h"
#include "GenSlots.h"
#include "JobScope.h"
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
    // A job's inputs in all (a model's weights travel with it: Sapiens 1B is 4.7 GB).
    constexpr uint64_t MaxGenInputBytes = 32ull * 1024 * 1024 * 1024;
    constexpr uint64_t MaxGenOutputBytes = 8ull * 1024 * 1024 * 1024;
    // One file either way: the larger of the two, so a single input can take all its room.
    constexpr uint64_t MaxGenFileBytes = MaxGenInputBytes > MaxGenOutputBytes ? MaxGenInputBytes : MaxGenOutputBytes;
    // Files each way, so a listing or a loop of tiny files stays bounded.
    constexpr int MaxGenFiles = 256;
    constexpr int DefaultGenTimeoutSeconds = 3600;
    constexpr int MaxGenExitCode = 255;
    // Detached jobs a computer has at once, waiting and running.
    constexpr int MaxGenJobsKept = 100;
    // Ended ones it keeps until fetched or removed (gen-jobs-kept): past that the oldest
    // goes, files and all, but never one that ended less than GenSettings::endedGrace ago.
    constexpr int DefaultGenEndedKept = 100;
    constexpr int MaxGenEndedKept = 500;

    struct GenRequest
    {
        // Shown to the other computer's user ("Generating <label> for <computer>").
        std::string label;
        // spec.json, as it is written into the job folder.
        std::string spec;
        // How many FILE frames follow the OK.
        int inputs{};
        // What it needs (GenSlots.h), as the asking end names it; empty: nothing named.
        std::vector<std::string> needs{};
        // The capabilities it requires there, as the asking end names them; empty: none.
        std::vector<std::string> required{};
    };
    // Why a job that requires capabilities did not go to a Gibson that knows none.
    inline constexpr const char* OlderThanCapabilities =
        "That computer's Gibson is older and offers no capabilities, so it cannot take a job that requires one (update it first).";

    // A name in a job folder: one plain file name (see ValidFileName: no slash,
    // not empty, no leading dot or control characters, at most 255 bytes).
    bool ValidGenName(std::string_view name);
    // How deep in out/ a file a job made may be: "a/b/c.txt" is three.
    constexpr int MaxGenOutputDepth = 8;
    constexpr size_t MaxGenOutputNameBytes = 1024;
    // A file's place in out/: ValidGenName names joined by "/", at most
    // MaxGenOutputDepth of them and MaxGenOutputNameBytes in all.
    bool ValidGenOutputName(std::string_view name);

    Fields EncodeGenRequest(const GenRequest& request);
    // Nullopt (and why, as the caller is told) for a request that cannot be taken.
    std::optional<GenRequest> ParseGenRequest(const Fields& fields, std::string& error);
    // The same request as GENSTART: a detached job.
    Fields EncodeGenStartRequest(const GenRequest& request);
    std::optional<GenRequest> ParseGenStartRequest(const Fields& fields, std::string& error);

    Fields EncodeGenCapsReply(const std::string& caps);
    std::optional<std::string> ParseGenCapsReply(const Fields& reply);
    // The worker's caps with "slots" added, when they are a JSON object; as they are otherwise.
    std::string GenCapsWithSlots(const std::string& caps, const std::string& slotsJson);
    // Whether `reply` is an older Gibson's answer to a request it does not know.
    bool IsUnknownRequest(const Fields& reply);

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
    // Nullopt for anything else, a bad name, or a size past MaxGenFileBytes.
    // Log lines and reasons are made safe to show.
    std::optional<GenFrame> ParseGenFrame(const Fields& fields);

    // The script the worker runs as, in the user's shell: `command verb arg`,
    // with what it writes on fd 3 and 4 as its stdout and stderr, so whatever
    // the shell's own startup files print is not mistaken for the worker's.
    // `environment` is exported first (after the startup files, so it wins).
    std::string GenWorkerScript(const std::string& command, const std::string& verb, const std::string& argument,
        const std::vector<std::pair<std::string, std::string>>& environment = {});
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

    // The plain files in `folder` and its subfolders (to MaxGenOutputDepth), named
    // by their path under it ("plots/fit.png") and sorted by it; links (to files or
    // folders), invalid names and anything else are left out. False (and `error`) when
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
    // Moves a job's output `partial`, received from `fingerprint`, into `folder` as
    // `wanted`, marked as from that computer. Replaces only an output a job brought
    // before (it has the mark); next to any other file of that name it takes
    // "wanted (2)"..., and says the name it took in `name`.
    bool KeepGenOutput(const std::string& partial, const std::string& folder, const std::string& wanted, const std::string& fingerprint,
        std::string& name);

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
        // The request named needs and that computer's Gibson is older: it went without them.
        bool needsDropped{};
        // It was taken in and all its inputs went: from here the worker may run, so a
        // failure is no longer one another computer could take over (gibson-gen --peer auto).
        bool sent{};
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
        // What it needs (never empty for a job this version took in; empty: one
        // from an older Gibson, which said nothing), and the slots it holds while it runs.
        std::vector<std::string> needs;
        GenSlotMap slots;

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
    // "worker", "needs" (["cpu"]), "slots" ({"cpu":0} while it runs)}]}, the
    // running ones first, then the line in order, then the rest oldest first.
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
        // The `oom` report: the worker (or part of it) was killed for memory.
        std::optional<JobOomReport> oom;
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
        // The request named needs and that computer's Gibson is older: it went without them.
        bool needsDropped{};
        // All its inputs went: it may be in line there even if the answer was lost.
        bool sent{};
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
        // Writes `fields` (with <needs> when `request` names some) and reads the
        // reply; an older Gibson's "unknown request" is asked again without them.
        bool Ask(const char* verb, const GenRequest& request, Fields& reply, bool& needsDropped);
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
        // What it needs (GenSlots.h).
        std::vector<std::string> needs;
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

    // One running job's state, shared by the GEN handler or GenJobs (which feed
    // it from the worker's thread) and GENSTATUS (any connection's thread).
    class GenJobState
    {
    public:
        // `id`: a detached job's; `startedAt` may be in the past (a job that ran on while Gibson was away).
        void Start(const std::string& peer, const std::string& label, double startedAt, const std::string& id = {},
            const std::vector<std::string>& needs = {});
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

    // Every job running here, attached and detached, each with its own state;
    // and the last one that ended. Thread-safe.
    class GenBoard
    {
    public:
        // A job starts, known by `key` (a detached job's id, or NewAttachedKey()): its state, started.
        std::shared_ptr<GenJobState> Begin(const std::string& key, const std::string& peer, const std::string& label, double startedAt,
            const std::string& id = {}, const std::vector<std::string>& needs = {});
        std::shared_ptr<GenJobState> Find(const std::string& key) const;
        // It ended: it is the last job now (if it had begun) and off the board.
        void End(const std::string& key, const std::string& outcome, double now);
        // The running jobs, the one that has run longest first, each with its key.
        std::vector<std::pair<std::string, GenJobSnapshot>> Running() const;
        // The last job that ended (its last* fields), and nothing running.
        GenJobSnapshot Last() const;
        // This computer's user asks to stop running jobs: those `which` picks
        // (null: all). How many were asked.
        int RequestStop(const std::function<bool(const GenJobSnapshot&)>& which = {});
        // A key of its own for an attached job.
        std::string NewAttachedKey();

    private:
        mutable std::mutex m_mutex;
        // In the order they began.
        std::vector<std::pair<std::string, std::shared_ptr<GenJobState>>> m_jobs;
        GenJobSnapshot m_last;
        uint64_t m_attached{};
    };

    // What GENSTATUS tells: the jobs running (oldest first, each with its
    // asking computer's name), the last one that ended, the line and the slots.
    struct GenStatusView
    {
        std::vector<GenJobSnapshot> running;
        std::vector<std::string> names;
        GenJobSnapshot last;
        int queued{};
        // GenSlotsJson and GenSlotsText; empty: left out.
        std::string slotsJson;
        std::string slotsText;
        // GenServicesText: a line each, after the jobs (empty: none).
        std::string servicesText;
        // Jobs it may run at once: past one, the text says how many run.
        int limit{1};
    };
    // GENSTATUS's JSON: {"running", then the job that has run longest: "label",
    // "for" (the asking computer's name), "job" (a detached job's id),
    // "elapsed", "progress" (null: none), "message", "remaining" (seconds, null
    // until there is progress), "lines"; "jobs": every running job in that
    // shape plus "worker" and "needs" (when any runs), "queued" (detached jobs
    // waiting, when any), "slots" (GenSlotsJson), "last": {"label", "outcome", "ago"}}.
    // The fields of the first job stay where older callers read them.
    std::string GenStatusJson(const GenStatusView& status, double now);
    // The same for people: "lifter-v3 for laptop: 42% · step 25000/60000 ·
    // running 12m, about 16m left" and the last log lines, for each running
    // job (after a line of how many run, when it may run several), or "Idle (last: ...)";
    // then a line for each service kept there.
    std::string GenStatusText(const GenStatusView& status, double now);
    // The same for one job (or none, with its last* fields).
    std::string GenStatusJson(const GenJobSnapshot& job, const std::string& peerName, double now);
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
    // GENSTOPSERVICE: its stop command's exit code and what it printed; nullopt and why
    // (no such service, none to run, an older Gibson).
    std::optional<int> StopGenService(Channel& channel, const std::string& name, std::string& output, std::string& error);
    // The caller-facing text of an ERR reply: an older Gibson's "unknown request" said plainly.
    std::string GenReplyError(const Fields& reply);

    // The GENJOB control frame (see the top), and back; nullopt for a bad one.
    // `job` is the first (or only) running job, with the computer's queue and
    // limit; `others` the jobs it runs beside it (at most MaxGenJobsAtOnce in all).
    Fields EncodeGenJob(const PeerGenJob& job, const std::vector<PeerGenJob>& others = {});
    std::optional<PeerGenJob> ParseGenJob(const Fields& frame, std::vector<PeerGenJob>* others = nullptr);

    // One job, as the callbacks below name it: its key (as on the GenBoard),
    // the asking computer's fingerprint and the job's label.
    struct GenJobRef
    {
        std::string key;
        std::string peer;
        std::string label;
        // What it needs (GenSlots.h), so its figure can show a GPU job as one.
        std::vector<std::string> needs{};
    };

    // One detached job waiting its turn, for the bricks beside a worker.
    struct GenQueuedJob
    {
        std::string id;
        std::string label;
        // The worker its spec names, when it names one; empty until then.
        std::string worker;
        std::vector<std::string> needs;
    };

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
        // What may run at once (gen-jobs, [gen-resources]).
        GenLimits limits{};
        // A job started (when: a detached job found running may have started
        // before this Gibson) and ended (worker threads), and how it went.
        std::function<void(const GenJobRef& job, double startedAt)> started{};
        std::function<void(const GenJobRef& job, const std::string& outcome)> ended{};
        // The worker printed a PROGRESS line (a worker thread).
        std::function<void(const GenJobRef& job, const GenProgress& progress)> progressed{};
        // The worker that has the job said its name (a worker thread).
        std::function<void(const GenJobRef& job, const std::string& worker)> workerNamed{};
        // The detached jobs waiting their turn, oldest first, each time that line changes (any thread).
        std::function<void(std::vector<GenQueuedJob> line)> queueChanged{};
        // The running jobs (attached and detached), for GENSTATUS.
        std::shared_ptr<GenBoard> board{std::make_shared<GenBoard>()};
        // Whether remote commands are on here (`remote-commands`, live). The worker
        // hears it as GIBSON_REMOTE_COMMANDS: gen-dispatch's `run` worker runs the
        // code a job carries, which is a remote command, so it runs only when this is on.
        const std::atomic<bool>* remoteCommands{};
        // What this computer offers now ([gen-capabilities]), asked each time a
        // job, GENSTATUS or GENCAPS wants it, so a changed gibson.conf counts at
        // once (Config::GenCapabilitiesReader); empty: `limits.capabilities` as set.
        std::function<GenCapabilities()> capabilities{};
        // How long a declared service may take to answer and to answer again, and how often its port is tried (GenServices.h).
        GenServiceTimes serviceTimes{};
        // The services kept here changed: one declared, taking its slots over, up or dropped (any thread).
        std::function<void()> servicesChanged{};
        // The local port llm-serve relays requests to (llm-backend on this computer), so a
        // service on it is shown as that backend; 0: llm-serve is off or its backend is elsewhere.
        int llmPort{};
        // Where each job runs: a user scope of its own with a memory cap (JobScope.h).
        GenJobScope scope{};
        // gen-jobs-kept, asked each time so a change counts at once; empty: DefaultGenEndedKept.
        std::function<int()> endedKept{};
        std::chrono::seconds endedGrace{std::chrono::hours(1)};
    };

    // The environment every gen-command gets from Gibson besides the slots: GIBSON_REMOTE_COMMANDS=1 or 0.
    std::vector<std::pair<std::string, std::string>> GenCommandEnvironment(const GenSettings& settings);
}
