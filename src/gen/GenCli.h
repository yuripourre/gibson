#pragma once

// gibson-gen's command line and what it prints, as pure functions:
//
//   gibson-gen peers [--json]
//   gibson-gen caps --peer <name>
//   gibson-gen status --peer <name> [--json]
//   gibson-gen run --peer <name> --spec spec.json [--input file]... --out <dir> [--label text]

#include "LocalApi.h"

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
