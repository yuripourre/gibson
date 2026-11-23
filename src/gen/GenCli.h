#pragma once

// gibson-gen's command line and what it prints, as pure functions:
//
//   gibson-gen peers [--json]
//   gibson-gen caps --peer <name>
//   gibson-gen status --peer <name> [--json]
//   gibson-gen run --peer <name> --spec spec.json [--input file]... --out <dir> [--label text] [--needs resource]...
//   gibson-gen start --peer <name> --spec spec.json [--input file]... [--label text] [--needs resource]...
//   gibson-gen jobs --peer <name> [--json]
//   gibson-gen attach --peer <name> <id> [--from N]
//   gibson-gen fetch --peer <name> <id> --out <dir> [--keep]
//   gibson-gen cancel --peer <name> <id>
//   gibson-gen remove --peer <name> <id>
//
// For run and start, `--peer auto` sends the job to the paired computer with room for it (PickPeer).

#include "LocalApi.h"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace Gibson
{
    // The job could not run (not paired, offline, refused, connection lost);
    // otherwise `run` exits with the worker's own code.
    constexpr int GenCannotRun = 70;
    constexpr int GenUsageStatus = 64;
    // A fingerprint prefix shorter than this names nothing (it would match too much).
    constexpr size_t MinFingerprintPrefix = 4;

    struct GenCommandLine
    {
        enum class Verb
        {
            Peers,
            Caps,
            Status,
            Run,
            // Detached jobs.
            Start,
            Jobs,
            Attach,
            Fetch,
            Cancel,
            Remove,
            Help,
        };
        Verb verb{Verb::Help};
        bool json{};
        std::string peer;
        std::string spec;
        std::vector<std::string> inputs;
        std::string out;
        // Empty: the spec file's name without .json.
        std::string label;
        // run, start: what the job needs there (GenSlots.h), sorted, each once; empty: what its spec says, else cpu.
        std::vector<std::string> needs;
        // A detached job (attach, fetch, cancel, remove).
        std::string id;
        // attach: the first log line to show (0: from the start).
        uint64_t from{};
        // fetch: leave the job there afterwards.
        bool keep{};
    };

    // `args` without the program name. Nullopt (and `error`) when it does not make sense.
    std::optional<GenCommandLine> ParseGenCommandLine(const std::vector<std::string>& args, std::string& error);
    std::string GenUsage();

    // The paired computer `query` stands for: its name (exactly, else ignoring
    // case), or the start of its fingerprint. Null, and why, for none or several.
    const ApiPeer* FindPeer(const std::vector<ApiPeer>& peers, const std::string& query, std::string& error);

    // `peers` as columns for a person, and as a JSON array.
    std::string PeersTable(const std::vector<ApiPeer>& peers);
    std::string PeersJson(const std::vector<ApiPeer>& peers);

    // `--peer auto`: choose the computer for a job (run, start).
    constexpr const char* AutoPeer = "auto";

    // What a computer has room for now, from the "slots" of its GENSTATUS JSON (GenSlotsJson).
    struct GenRoom
    {
        int jobsFree{};
        int running{};
        int queued{};
        struct Resource
        {
            // Nullopt: no limit set.
            std::optional<int> limit;
            std::optional<int> free;
            bool operator==(const Resource&) const = default;
        };
        std::map<std::string, Resource> resources;
        std::string defaultResource{"cpu"};
        bool operator==(const GenRoom&) const = default;
    };
    // Nullopt when there are no slots in it (an older Gibson) or it is not JSON.
    std::optional<GenRoom> ParseGenRoom(const std::string& statusJson);

    struct GenCandidate
    {
        ApiPeer peer;
        GenRoom room;
    };
    // Where a job that needs `needs` (empty: the computer's default resource) goes:
    //   1. a computer where it starts now: a gen-jobs slot and every resource it
    //      needs free (the most room left wins, then fewer running);
    //   2. else the one with the shortest line (then fewer running), where it waits.
    // A computer that allows none of a resource it needs (limit 0) never takes it.
    // Its index, or -1 when none can take it.
    int PickPeer(const std::vector<GenCandidate>& candidates, const std::vector<std::string>& needs);
    // What a spec.json says the job needs ("needs": "gpu" or ["gpu", "cpu"]); empty when nothing.
    std::vector<std::string> SpecNeeds(const std::string& specJson);
    // "2 of 3 jobs free · gpu 1 free" for the line that says where it went.
    std::string GenRoomText(const GenRoom& room);

    // What a job is called when no --label is given: the spec's file name without .json.
    std::string DefaultGenLabel(const std::string& specPath);
}
