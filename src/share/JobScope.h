#pragma once

// Where a generation job runs: a systemd user scope of its own, with a memory
// cap, so a job that runs away with the memory is the one the kernel kills.
//
// Without it a job sits in Gibson's own cgroup: the desktop Gibson's is the
// GNOME session, so an out-of-memory kill there takes the session, Gibson and
// every other job down with it (a Blender at 113 of 123 GB did, on a GPU peer).
//
// The job's own shell counts the out-of-memory kills of its cgroup before and
// after the worker (memory.events), so the job says it was killed for memory
// even where no scope could be made (a kill by the kernel's global OOM killer
// is counted there too).

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Gibson
{
    struct GenJobScope
    {
        // Run each job in a scope of its own (a user manager answers here).
        bool use{};
        // Its MemoryMax in bytes; 0: no cap.
        uint64_t memoryMax{};
    };

    // What `gen-memory-max` says, for a computer with `total` bytes of memory:
    // empty or "auto": total less max(4 GiB, 10%); "off": no cap; "<n>G", "<n>M",
    // "<n>K" or plain bytes; "<n>%" of the total. Never more than the total and,
    // as a cap, never under 256 MiB. nullopt: it is none of these.
    std::optional<uint64_t> JobMemoryMax(std::string_view setting, uint64_t total);

    // The scope's unit name for a job's key ("gibson-job-<key>-<8 random hex>"),
    // only letters, digits and dashes kept from the key; never the same twice.
    std::string JobScopeUnit(std::string_view key);

    // `argv` run in `scope`: systemd-run --user --scope with the cap, the kill of
    // one process leaving the rest of the scope alone (OOMPolicy=continue, so the
    // supervisor still writes the exit code), when `scope.use`; `argv` itself otherwise.
    std::vector<std::string> ScopedArgv(const std::vector<std::string>& argv, const std::string& unit, const GenJobScope& scope);

    // The scope of this computer's jobs: scopes when `wanted` and they work here,
    // capped at what `setting` says for its memory (an unreadable setting: auto,
    // with a line on stderr).
    GenJobScope MakeJobScope(bool wanted, std::string_view setting);

    // Where systemd-run is (found on PATH once; /usr/bin/systemd-run when it is not).
    std::string SystemdRunPath();

    // Whether systemd-run can make a user scope with those properties here
    // (asked once, then remembered).
    bool UserScopesWork();

    // What the shell measures when its worker ends: kills since it started, the
    // most the cgroup ever held, and its cap (0: none).
    struct JobOomReport
    {
        uint64_t kills{};
        uint64_t peakBytes{};
        uint64_t limitBytes{};
    };
    // "<kills> <peak> <max|limit>" as the scripts write it; nullopt otherwise or for no kills.
    std::optional<JobOomReport> ParseJobOomReport(std::string_view text);
    // "Killed: out of memory (it reached 112.9 GB of the 110.0 GB a job may use)."
    std::string DescribeJobOom(const JobOomReport& report);

    // Shell lines that raise the job's oom_score_adj to 500 (the kernel kills it
    // before Gibson when memory runs out) and set `oomk0` to the cgroup's oom_kill count (before the
    // worker), and that write the report to `"$oomto"` (a file; "-" for fd 4 as
    // "OOM <report>") when it grew (after it). POSIX sh, no bashisms.
    std::string JobOomBefore();
    std::string JobOomAfter();

    // An attached worker's argv, measured: a shell that runs `argv`, reports a
    // kill on fd 4 as "OOM <report>", and exits with its code. TERM, INT and HUP
    // to the group still reach the worker; the shell waits for it. Windows: `argv` as it is.
    std::vector<std::string> OomWatchedArgv(const std::vector<std::string>& argv);
    // The line an attached worker's shell writes when it was killed for memory.
    std::optional<JobOomReport> ParseJobOomLine(std::string_view line);
}
