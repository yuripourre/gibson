#pragma once

// The pairing requests a headless Gibson is waiting to have answered. With no
// screen to show the code on, each one waits here (and in the log) until its
// user types the code the other computer shows into `gibson-headless accept`,
// or until it expires, which counts as declined.

#include "ShareTypes.h"

#include <functional>
#include <string>
#include <vector>

namespace Gibson
{
    // At most this many wait at once; the oldest goes (declined) for a new one.
    constexpr size_t MaxPendingPairs = 8;

    struct PendingPair
    {
        std::string fingerprint;
        std::string name;
        std::string code;
        // Seconds (on the caller's monotonic clock) after which it is gone.
        double expiresAt{};
    };

    // Only the digits of what was typed: "123 456" and "123-456" are 123456.
    std::string NormalizePairCode(const std::string& typed);

    class PairQueue
    {
    public:
        using Answer = std::function<void(bool accept)>;

        enum class Outcome
        {
            Answered,
            // No request waits with that code (never came, expired or answered).
            NotFound,
            // Two wait with the same code: neither is answered, the user must wait for one to go.
            Ambiguous,
        };

        // Waits for an answer until `now` + PairPromptSeconds. A new request from
        // a computer already waiting replaces its old one (declined).
        void Add(const PairPrompt& prompt, Answer answer, double now);
        // Answers the request with `code` (as typed) and forgets it; `which` gets it when found.
        Outcome Respond(const std::string& code, bool accept, double now, PendingPair* which = nullptr);
        // What still waits, oldest first.
        std::vector<PendingPair> Pending(double now);

    private:
        struct Entry
        {
            PendingPair pending;
            Answer answer;
        };

        void Expire(double now);

        std::vector<Entry> m_entries;
    };
}
