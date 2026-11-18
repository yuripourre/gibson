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

#include "LocalApi.h"

#include <cstdint>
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

    // What a job is called when no --label is given: the spec's file name without .json.
    std::string DefaultGenLabel(const std::string& specPath);
}
