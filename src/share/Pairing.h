#pragma once

// Pairing two computers: answering a stranger who asks (a prompt on our
// screen, throttled) and asking another computer ourselves. Both sides end
// up in the peer book and report the new pair on the main thread.

#include "BulkClient.h"
#include "GuardedPeerBook.h"
#include "PromptThrottle.h"
#include "ShareTypes.h"
#include "WorkerPool.h"

#include <functional>
#include <string>

namespace Gibson
{
    class Pairing
    {
    public:
        struct Hooks
        {
            // A stranger wants to pair; the callee answers through `answer(true)`.
            AskPairing ask;
            // Main thread: `fingerprint` is now paired.
            std::function<void(const std::string& fingerprint, const std::string& name)> paired;
        };

        Pairing(WorkerPool& pool, GuardedPeerBook& book, const BulkClient& client, const Identity& identity, const std::string& selfName,
            Hooks hooks);

        // A computer asked us to pair (worker thread, on its connection).
        void Handle(Channel& channel, const Fields& request, const std::string& address);
        // Asks the computer at `address:port` to pair (starts a worker).
        // `progress` runs on the main thread: the code first, then the result.
        void Ask(const std::string& fingerprint, const std::string& address, uint16_t port, std::function<void(const PairProgress&)> progress);

    private:
        // Shows the prompt with `code` and waits for the answer, up to a minute.
        bool Prompt(const std::string& peer, const std::string& name, const std::string& code);
        // The nonces of one attempt, as the answerer: ours out, theirs checked against
        // their commitment. The code both screens show, or empty when it went wrong.
        static std::string ExchangeNonces(Channel& channel, const std::string& peer, const std::string& self, const std::string& commit);

        WorkerPool& m_pool;
        GuardedPeerBook& m_book;
        const BulkClient& m_client;
        const Identity& m_identity;
        const std::string& m_selfName;
        Hooks m_hooks;
        PromptThrottle m_throttle;
    };
}
