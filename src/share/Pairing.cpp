#include "Pairing.h"

#include "Names.h"
#include "ShareClock.h"

#include <chrono>
#include <condition_variable>
#include <mutex>

namespace Gibson
{
    namespace
    {
        constexpr int PromptPollMs = 250;
        constexpr int PairReplyExtraSeconds = 15;

        // The answer to one prompt, shared between the screen and the waiting thread.
        struct PendingPair
        {
            std::mutex mutex;
            std::condition_variable answered;
            int answer{-1};

            void Set(bool accept)
            {
                std::lock_guard lock(mutex);
                if (answer < 0)
                {
                    answer = accept ? 1 : 0;
                    answered.notify_all();
                }
            }
        };

        std::string PairFailure(const std::string& why)
        {
            if (why == "declined")
            {
                return "The other computer declined.";
            }
            if (why == "busy")
            {
                return "The other computer is busy. Try again in a minute.";
            }
            if (why == "outdated" || why == "unknown request")
            {
                return "One of the two Gibsons is too old to pair safely. Update both.";
            }
            if (why == "no code")
            {
                // An answer of OK with no code to compare: a Gibson from before both
                // sides checked it, or a computer pretending to be one already paired.
                return "The other computer answered without a code to check, so it was not paired. "
                       "Update Gibson there, or remove this computer there, and try again.";
            }
            if (why == "mismatch")
            {
                return "The code was not confirmed here, so it was not paired.";
            }
            return "Pairing failed (" + why + ").";
        }
    }

    Pairing::Pairing(WorkerPool& pool, GuardedPeerBook& book, const BulkClient& client, const Identity& identity, const std::string& selfName, Hooks hooks)
        : m_pool{pool}
        , m_book{book}
        , m_client{client}
        , m_identity{identity}
        , m_selfName{selfName}
        , m_hooks{std::move(hooks)}
    {
    }

    bool Pairing::Prompt(const std::string& peer, const std::string& name, const std::string& code)
    {
        auto pending = std::make_shared<PendingPair>();
        m_pool.Post([this, pending, peer, name, code] {
            if (!m_hooks.ask)
            {
                pending->Set(false);
                return;
            }
            m_hooks.ask({peer, name, code}, [pending](bool accept) { pending->Set(accept); });
        });
        std::unique_lock lock(pending->mutex);
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(PairPromptSeconds);
        while (pending->answer < 0 && !m_pool.Stopping() && std::chrono::steady_clock::now() < deadline)
        {
            pending->answered.wait_for(lock, std::chrono::milliseconds(PromptPollMs));
        }
        const bool accepted = pending->answer == 1;
        // An unanswered prompt counts as declined, for later answers too.
        if (pending->answer < 0)
        {
            pending->answer = 0;
        }
        return accepted;
    }

    void Pairing::Handle(Channel& channel, const Fields& request, const std::string& address)
    {
        const std::string peer = channel.PeerFingerprint();
        const std::string name = SanitizeText(request.size() > 1 ? request[1] : "", MaxPeerNameBytes);
        // Already trusted (they forgot us): asked again all the same, since the
        // asker only trusts a code it was shown. It keeps the name it was paired
        // under, so it cannot take another computer's.
        const std::string known = m_book.IsPaired(peer) ? m_book.NameOf(peer) : std::string();
        if (m_book.IsBlocked(peer))
        {
            channel.WriteFrame({"ERR", "refused"});
            return;
        }
        // PAIR <name> <commitment>. One without the commitment is from a Gibson
        // that pairs the old way, whose code a stranger could steer: refused.
        const std::string commit = request.size() > 2 ? request[2] : "";
        if (!ValidPairingHex(commit))
        {
            channel.WriteFrame({"ERR", "outdated"});
            return;
        }
        // One prompt at a time, a few a minute, none for one just declined, and
        // a few from one address however many certificates it makes up.
        if (!m_throttle.TryBegin(peer, address, Now()))
        {
            channel.WriteFrame({"ERR", "busy"});
            return;
        }
        const std::string code = ExchangeNonces(channel, peer, m_identity.Fingerprint(), commit);
        const bool accepted = !code.empty() && Prompt(peer, name, code);
        m_throttle.End(peer, address, accepted, Now());
        if (code.empty())
        {
            channel.WriteFrame({"ERR", "failed"});
            return;
        }
        if (!accepted)
        {
            channel.WriteFrame({"ERR", "declined"});
            return;
        }
        const std::string kept = known.empty() ? name : known;
        m_book.Pair(peer, kept, address, Now());
        m_pool.Post([this, peer, kept] { m_hooks.paired(peer, kept); });
        channel.WriteFrame({"OK", m_selfName});
    }

    std::string Pairing::ExchangeNonces(Channel& channel, const std::string& peer, const std::string& self, const std::string& commit)
    {
        const std::string ours = PairingNonce();
        Fields reveal;
        if (ours.empty() || !channel.WriteFrame({"NONCE", ours}) || !channel.ReadFrame(reveal) || reveal.size() != 2 || reveal[0] != "REVEAL" ||
            !ValidPairingHex(reveal[1]) || PairingCommit(reveal[1]) != commit)
        {
            return {};
        }
        return PairingCode(peer, self, reveal[1], ours);
    }

    void Pairing::Ask(const std::string& fingerprint, const std::string& address, uint16_t port, std::function<void(const PairProgress&)> progress)
    {
        m_pool.Spawn([this, fingerprint, address, port, progress] {
            auto fail = [this, progress](const std::string& code, const std::string& text) {
                m_pool.Post([progress, code, text] { progress({code, true, false, text, {}}); });
            };
            std::string error;
            TrackedChannel channel = m_client.Connect(address, port, fingerprint, error);
            if (!channel)
            {
                fail("", "Could not connect.");
                return;
            }
            // Commit to our nonce, hear theirs, then reveal ours: only now is the code fixed.
            const std::string ours = PairingNonce();
            Fields nonce;
            if (ours.empty() || !channel->WriteFrame({"PAIR", m_selfName, PairingCommit(ours)}) || !channel->ReadFrame(nonce) || nonce.empty())
            {
                fail("", "Pairing failed (no answer).");
                return;
            }
            if (nonce[0] != "NONCE" || nonce.size() != 2 || !ValidPairingHex(nonce[1]))
            {
                // Refused, busy, a Gibson too old to pair safely, or an OK with no
                // code: never trusted, since nobody here has seen a code match.
                fail("", PairFailure(nonce[0] == "OK" ? std::string("no code") : BulkClient::ReasonOf(nonce, "no answer")));
                return;
            }
            const std::string code = PairingCode(m_identity.Fingerprint(), fingerprint, ours, nonce[1]);
            if (!channel->WriteFrame({"REVEAL", ours}))
            {
                fail(code, "Pairing failed (no answer).");
                return;
            }
            // Our user compares the code too: the other side's yes alone proves
            // nothing when the other side is whoever answered at that address.
            auto pending = std::make_shared<PendingPair>();
            m_pool.Post([progress, code, pending] {
                PairProgress shown{code, false, false, "", {}};
                shown.confirm = [pending](bool matches) { pending->Set(matches); };
                progress(shown);
            });
            bool matches = false;
            {
                std::unique_lock lock(pending->mutex);
                const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(PairPromptSeconds);
                while (pending->answer < 0 && !m_pool.Stopping() && std::chrono::steady_clock::now() < deadline)
                {
                    pending->answered.wait_for(lock, std::chrono::milliseconds(PromptPollMs));
                }
                matches = pending->answer == 1;
                if (pending->answer < 0)
                {
                    pending->answer = 0;
                }
            }
            if (!matches)
            {
                fail(code, PairFailure("mismatch"));
                return;
            }
            channel->SetTimeout(PairPromptSeconds + PairReplyExtraSeconds);
            Fields reply;
            const bool answered = channel->ReadFrame(reply) && !reply.empty();
            channel.Reset();
            if (answered && reply[0] == "OK")
            {
                const std::string name = SanitizeText(reply.size() > 1 ? reply[1] : "", MaxPeerNameBytes);
                m_book.Pair(fingerprint, name, address, Now());
                m_pool.Post([this, fingerprint, name, progress, code] {
                    m_hooks.paired(fingerprint, name);
                    progress({code, true, true, "", {}});
                });
                return;
            }
            fail(code, PairFailure(answered ? BulkClient::ReasonOf(reply, "no answer") : "no answer"));
        });
    }
}
