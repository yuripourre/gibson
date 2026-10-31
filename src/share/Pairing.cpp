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

    bool Pairing::Prompt(const std::string& peer, const std::string& name)
    {
        auto pending = std::make_shared<PendingPair>();
        const std::string code = PairingCode(m_identity.Fingerprint(), peer);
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
        if (m_book.IsPaired(peer))
        {
            // Already trusted (they forgot us): nothing to ask.
            m_book.Pair(peer, name, address, Now());
            channel.WriteFrame({"OK", m_selfName});
            return;
        }
        if (m_book.IsBlocked(peer))
        {
            channel.WriteFrame({"ERR", "refused"});
            return;
        }
        // One prompt at a time, a few a minute, none for one just declined.
        if (!m_throttle.TryBegin(peer, Now()))
        {
            channel.WriteFrame({"ERR", "busy"});
            return;
        }
        const bool accepted = Prompt(peer, name);
        m_throttle.End(peer, accepted, Now());
        if (!accepted)
        {
            channel.WriteFrame({"ERR", "declined"});
            return;
        }
        m_book.Pair(peer, name, address, Now());
        m_pool.Post([this, peer, name] { m_hooks.paired(peer, name); });
        channel.WriteFrame({"OK", m_selfName});
    }

    void Pairing::Ask(const std::string& fingerprint, const std::string& address, uint16_t port, std::function<void(const PairProgress&)> progress)
    {
        m_pool.Spawn([this, fingerprint, address, port, progress] {
            std::string error;
            TrackedChannel channel = m_client.Connect(address, port, fingerprint, error);
            if (!channel)
            {
                m_pool.Post([progress] { progress({"", true, false, "Could not connect."}); });
                return;
            }
            const std::string code = PairingCode(m_identity.Fingerprint(), fingerprint);
            m_pool.Post([progress, code] { progress({code, false, false, ""}); });
            channel->SetTimeout(PairPromptSeconds + PairReplyExtraSeconds);
            Fields reply;
            const bool answered = channel->WriteFrame({"PAIR", m_selfName}) && channel->ReadFrame(reply) && !reply.empty();
            channel.Reset();
            if (answered && reply[0] == "OK")
            {
                const std::string name = SanitizeText(reply.size() > 1 ? reply[1] : "", MaxPeerNameBytes);
                m_book.Pair(fingerprint, name, address, Now());
                m_pool.Post([this, fingerprint, name, progress, code] {
                    m_hooks.paired(fingerprint, name);
                    progress({code, true, true, ""});
                });
                return;
            }
            const std::string why = answered ? BulkClient::ReasonOf(reply, "no answer") : "no answer";
            const std::string text = PairFailure(why);
            m_pool.Post([progress, code, text] { progress({code, true, false, text}); });
        });
    }
}
