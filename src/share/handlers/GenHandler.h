#pragma once

// GENCAPS, GEN and GENSTATUS: what the worker here can make, a job run by it
// for a paired computer (in a job folder of its own that is gone afterwards),
// and what that job is doing (GenJobState, fed by the worker's PROGRESS lines).

#include "BulkRouter.h"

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
    // `stop`, when given, ends it early (the owner is going away).
    std::optional<std::string> RunGenVerb(const std::string& command, const std::string& verb, int seconds, size_t maxBytes, std::string& why,
        const std::function<bool()>& stop = {});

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

    class GenHandler : public BulkHandler
    {
    public:
        std::string_view Verb() const override { return "GEN"; }
        size_t FieldCount() const override { return 4; }
        BulkNext Handle(BulkSession& session, const Fields& request) override;

    private:
        // One job at a time on this computer.
        std::atomic<bool> m_busy{false};
    };
}
