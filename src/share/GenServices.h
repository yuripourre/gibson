#pragma once

// Services a job leaves running: a job starts a program that serves in the
// background (a model server) and ends, and the computer keeps the service in
// mind by its port, not by a job. As pure functions; GenJobs holds the list.
//
// The job declares it with a stderr line, anywhere in its output:
//
//   SERVICE <name> <port> [needs=<resource>,...] [stop=<command, to the end of the line>]
//
// A line rather than a field of spec.json because the job only knows the port
// once it has started the program (it may pick a free one), and any worker,
// gen-dispatch's run worker or a program of its own, can print it. <name>
// follows the resource rules (1-32 of [a-z0-9._-], folded), <port> is 1-65535,
// `needs` names what it holds while it serves (GenSlots.h), and `stop` is run
// in the user's login shell by `gibson-gen stop-service`. Declaring a name
// again replaces it. An older Gibson passes the line on as any other.
//
// Its slots: while the job that declared it still runs, the job holds them; when
// the job ends they pass to the service (the slot the job held of a resource
// both name, else the lowest free one). Its port is tried every few seconds
// (a TCP connect to 127.0.0.1): it is up once it answers; one that has answered
// is dropped after it has not for `graceSeconds` (a restart does not lose it),
// and one that never answers within `startSeconds` of being declared is
// dropped too, said in the log. Dropping frees its slots.

#include "GenSlots.h"
#include "Wire.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Gibson
{
    inline constexpr size_t MaxGenServices = 16;
    inline constexpr size_t MaxGenServiceStopBytes = 1024;

    struct GenServiceDeclaration
    {
        std::string name;
        int port{};
        std::vector<std::string> needs;
        // Empty: it cannot be stopped from here.
        std::string stop;
        bool operator==(const GenServiceDeclaration&) const = default;
    };
    // A `SERVICE ...` line; nullopt for any other line. A bad one says why in `error`
    // (empty for a line that is not a SERVICE line at all).
    std::optional<GenServiceDeclaration> ParseGenServiceLine(std::string_view line, std::string& error);

    // One declared service, as the computer keeps it (and its services file).
    struct GenServiceRecord
    {
        GenServiceDeclaration service;
        // The job that declared it: a detached job's id or an attached job's key, its label and the asking computer's fingerprint.
        std::string job;
        std::string label;
        std::string peer;
        // Its job still runs (and holds the slots); otherwise `slots` are the service's.
        bool pending{};
        GenSlotMap slots;
        // Seconds since the epoch: declared; first answered (0: not yet); stopped answering (0: it answers).
        double declaredAt{};
        double upAt{};
        double downSince{};
        bool operator==(const GenServiceRecord&) const = default;
    };

    // How long a service may take: to answer at first, and to answer again; and how often it is tried.
    struct GenServiceTimes
    {
        double startSeconds{600};
        double graceSeconds{15};
        int checkMs{3000};
    };

    enum class GenServiceFate
    {
        Keep,
        // It answered before and has not for graceSeconds.
        Gone,
        // It never answered within startSeconds.
        NeverOpened,
    };
    // One try of its port at `now` (`answering`): `record` updated, and whether it stays.
    GenServiceFate CheckGenService(GenServiceRecord& record, bool answering, double now, const GenServiceTimes& times);
    // "up", "starting" (not answered yet) or "down" (answered, not now: within the grace).
    std::string_view GenServiceState(const GenServiceRecord& record);

    // Whether something listens on 127.0.0.1:`port` (a TCP connect, at most `timeoutMs`).
    bool GenPortAnswers(int port, int timeoutMs = 1000);

    // The services file: one JSON object a line. Lines that are not a service are skipped.
    std::string EncodeGenServices(const std::vector<GenServiceRecord>& services);
    std::vector<GenServiceRecord> ParseGenServices(std::string_view text);

    // GENSTATUS and GENCAPS give them under "slots": [{"name","port","state","needs":[...],
    // "slots":{"gpu":0} ({} while its job holds them),"job","label","stop" (whether it
    // can be stopped),"since" (seconds in that state),"llm" (its port is `llmPort`:
    // the server llm-serve relays to here; 0: llm-serve is off or its backend is elsewhere)}].
    std::string GenServicesJson(const std::vector<GenServiceRecord>& services, double now, int llmPort = 0);
    // For people, a line each: "Service strata on port 8080: up 2h · gpu · from strata launch",
    // with " · llm-serve's backend" for the one on `llmPort`.
    std::string GenServicesText(const std::vector<GenServiceRecord>& services, double now, int llmPort = 0);

    // GENSTOPSERVICE <name>: reply OK <exit-code> <output-hex>, or ERR <why>.
    Fields EncodeGenStopServiceRequest(const std::string& name);
    std::optional<std::string> ParseGenStopServiceRequest(const Fields& fields);
}
