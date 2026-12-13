#pragma once

// GENCAPS, GEN and GENSTATUS: what the worker here can make (and the slots
// free), a job run by it for a paired computer (in a job folder of its own
// that is gone afterwards), and what the jobs here are doing (each one's
// GenJobState on the GenBoard, fed by its worker's PROGRESS lines).
// GENSTOPSERVICE stops a service a job declared (GenServices.h).

#include "BulkRouter.h"
#include "Generation.h"

#include <atomic>
#include <functional>
#include <optional>
#include <string>

namespace Gibson
{
    // How long `<gen-command> caps` may take.
    constexpr int GenCapsTimeoutSeconds = 60;

    // Runs `<command> <verb>` in the user's login shell (as GENCAPS does): what it
    // printed, trimmed; nullopt and `why` (" in time", ": <its last stderr line>",
    // or CannotStart's text) when it failed, said nothing or printed more than `maxBytes`.
    // `stop`, when given, ends it early (the owner is going away). `environment` is
    // exported to it (GenCommandEnvironment).
    std::optional<std::string> RunGenVerb(const std::string& command, const std::string& verb, int seconds, size_t maxBytes, std::string& why,
        const std::function<bool()>& stop = {}, const std::vector<std::pair<std::string, std::string>>& environment = {});

    // How long a service's stop command may take.
    constexpr int GenStopTimeoutSeconds = 120;

    // Runs `command` in the user's login shell in the home folder (a service's
    // stop=): its exit code, with the end of what it printed on stdout and stderr
    // (at most `maxBytes`) in `output`; nullopt and `why` when it could not start
    // or ran past `seconds` (it is stopped then).
    std::optional<int> RunGenCommand(const std::string& command, int seconds, size_t maxBytes, std::string& output, std::string& why);

    // GENSTOPSERVICE <name>: runs that service's stop command here (GenServices.h);
    // OK <exit-code> <output-hex>, or ERR <why> (no such service, no stop command).
    class GenStopServiceHandler : public BulkHandler
    {
    public:
        std::string_view Verb() const override { return "GENSTOPSERVICE"; }
        size_t FieldCount() const override { return 2; }
        BulkNext Handle(BulkSession& session, const Fields& request) override;
    };

    class GenCapsHandler : public BulkHandler
    {
    public:
        std::string_view Verb() const override { return "GENCAPS"; }
        size_t FieldCount() const override { return 1; }
        BulkNext Handle(BulkSession& session, const Fields& request) override;
    };

    class GenStatusHandler : public BulkHandler
    {
    public:
        std::string_view Verb() const override { return "GENSTATUS"; }
        size_t FieldCount() const override { return 1; }
        BulkNext Handle(BulkSession& session, const Fields& request) override;
    };

    // GEN with four fields, five (<needs>) or six (<needs> <requires>): one handler each, as the router matches the count.
    class GenHandler : public BulkHandler
    {
    public:
        explicit GenHandler(size_t fields = 4)
            : m_fields{fields}
        {
        }
        std::string_view Verb() const override { return "GEN"; }
        size_t FieldCount() const override { return m_fields; }
        BulkNext Handle(BulkSession& session, const Fields& request) override;

    private:
        size_t m_fields;
    };

    // What a job asks for in the end: the request's <needs> and its spec's
    // "needs" together, or the default; nullopt and what to answer when they
    // are bad, or this computer can never run them, or it does not offer every
    // capability the request's <requires> and the spec's "requires" name.
    std::optional<std::vector<std::string>> GenJobNeeds(const GenRequest& request, const GenLimits& limits, std::string& error);
}
