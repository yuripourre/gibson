#pragma once

// gibson-gen's command line and what it prints, as pure functions:
//
//   gibson-gen peers [--json]
//   gibson-gen offers [--json]
//   gibson-gen caps --peer <name>
//   gibson-gen status --peer <name> [--json]
//   gibson-gen run --peer <name> --spec spec.json [--input file]... --out <dir> [--label text] [--needs resource]... [--requires capability]...
//   gibson-gen start --peer <name> --spec spec.json [--input file]... [--label text] [--needs resource]... [--requires capability]...
//   gibson-gen jobs --peer <name> [--json]
//   gibson-gen attach --peer <name> <id> [--from N]
//   gibson-gen fetch --peer <name> <id> --out <dir> [--keep]
//   gibson-gen cancel --peer <name> <id>
//   gibson-gen remove --peer <name> <id>
//   gibson-gen stop-service --peer <name> <service>
//
// For run and start, `--peer auto` sends the job to the paired computer with room for it (PickPeer)
// among those that offer every capability it requires.

#include "GenServices.h"
#include "GenSlots.h"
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
            Offers,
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
            // A service a job declared there (GenServices.h).
            StopService,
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
        // run, start: the capabilities it requires there (GenSlots.h), sorted, each once; the spec's "requires" add to them.
        std::vector<std::string> required;
        // run, start with --peer auto: computers it must not go to (names or the start of fingerprints, --avoid).
        std::vector<std::string> avoid;
        // A detached job (attach, fetch, cancel, remove).
        std::string id;
        // stop-service: the service's name.
        std::string service;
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
    // How many computers --peer auto tries, one after another, for a job none of them took in.
    constexpr int MaxAutoTries = 4;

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
        // What it offers ([gen-capabilities]); nullopt: its Gibson says nothing of
        // capabilities (it is older), so it takes no job that requires one.
        std::optional<GenCapabilities> capabilities;
        // The services jobs left running there (GenServices.h); their slots are already in `resources`.
        struct Service
        {
            std::string name;
            int port{};
            // up, starting or down.
            std::string state;
            std::vector<std::string> needs;
            bool operator==(const Service&) const = default;
        };
        std::vector<Service> services;
        bool operator==(const GenRoom&) const = default;
    };
    // Nullopt when there are no slots in it (an older Gibson) or it is not JSON.
    std::optional<GenRoom> ParseGenRoom(const std::string& statusJson);
    // Whether `room` offers every one of `required`.
    bool OffersAll(const GenRoom& room, const std::vector<std::string>& required);
    // Why `name` (its room as read) takes no job requiring `required`; empty when it offers them all.
    std::string OffersRefusal(const std::string& name, const GenRoom& room, const std::vector<std::string>& required);

    struct GenCandidate
    {
        ApiPeer peer;
        GenRoom room;
    };
    // Where a job that needs `needs` (empty: the computer's default resource) and
    // requires `required` goes, among the computers that offer all of `required`:
    //   1. a computer where it starts now: a gen-jobs slot and every resource it
    //      needs free (the most room left wins, then fewer running);
    //   2. else the one with the shortest line (then fewer running), where it waits.
    // A computer that allows none of a resource it needs (limit 0) never takes it,
    // nor one that says nothing of capabilities when the job requires any.
    // Its index, or -1 when none can take it.
    int PickPeer(const std::vector<GenCandidate>& candidates, const std::vector<std::string>& needs, const std::vector<std::string>& required = {});
    // Why --peer auto found no computer for a job requiring `required`: what each one asked offers.
    std::string NoOffererText(const std::vector<GenCandidate>& candidates, const std::vector<std::string>& required);

    // `gibson-gen offers`: one paired computer online, and what it said (nullopt:
    // no room to read, because it takes no jobs or did not answer; `why` says which).
    struct GenOffer
    {
        ApiPeer peer;
        std::optional<GenRoom> room;
        std::string why;
    };
    // For people, a block each: its name, address and free slots, then a line per capability.
    std::string OffersText(const std::vector<GenOffer>& offers);
    // A JSON array: [{"name","fingerprint","address","port","user","capabilities" ({...}, or null: its
    // Gibson says nothing of them), "slots" ({"jobs":{"free","running"},"queued","resources":{"<name>":
    // {"limit","free"}}}, or null), "error" (only when it gave no slots: why)}].
    std::string OffersJson(const std::vector<GenOffer>& offers);
    // What a spec.json says the job needs ("needs": "gpu" or ["gpu", "cpu"]); empty when nothing.
    std::vector<std::string> SpecNeeds(const std::string& specJson);
    // "2 of 3 jobs free · gpu 1 free" for the line that says where it went.
    std::string GenRoomText(const GenRoom& room);

    // What a job is called when no --label is given: the spec's file name without .json.
    std::string DefaultGenLabel(const std::string& specPath);
}
