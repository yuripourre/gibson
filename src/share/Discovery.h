#pragma once

// Finding the other computers on the network: this machine's beacons (UDP
// broadcasts at start, then now and then, and a goodbye), the beacons heard,
// and the one direct answer to a newcomer. Main thread.

#include "Net.h"
#include "Wire.h"

#include <gio/gio.h>

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace Gibson
{
    // Beacons: bursts at start (seconds after), then keepalives with jitter.
    constexpr unsigned AnnounceBurstMs[] = {0, 1000, 3000};
    constexpr double KeepaliveJitter = 0.2;
    // Answers to a query wait up to this long, so a crowd does not all answer at once.
    constexpr unsigned QueryReplyJitterMs = 500;
    constexpr double QueryReplyMinGapSeconds = 1.0;

    struct DiscoverySettings
    {
        std::string fingerprint;
        std::string name;
        // Where this computer's ssh listens.
        uint16_t port{};
        // Several instances on one machine, for tests: loopback counts as a network.
        bool testMode{};
        // Where beacons are sent and heard; tests give each run its own, so
        // runs side by side (and Gibson itself) do not find each other.
        uint16_t beaconPort{BeaconPort};
        // The account Gibson runs as, which ssh logs in as.
        std::string user;
    };

    class Discovery
    {
    public:
        // A beacon from another computer on our network; `address` is where it came from.
        using BeaconHeard = std::function<void(const Beacon& beacon, uint32_t address)>;

        explicit Discovery(BeaconHeard heard)
            : m_heard{std::move(heard)}
        {
        }
        ~Discovery();
        Discovery(const Discovery&) = delete;
        Discovery& operator=(const Discovery&) = delete;

        // Opens the socket, announces, and keeps announcing.
        void Start(DiscoverySettings settings);
        // The network changed or the machine woke: look at the interfaces again and announce.
        void Reannounce();
        void SayGoodbye(bool asleep);
        // True from a goodbye until the next announcement.
        bool GoodbyeSent() const { return m_goodbyeSent; }
        // Answers a newcomer's query once (after a random moment), so it learns of us.
        void AnswerQuery(const std::string& fingerprint, uint32_t address);

        void ForgetRepliesForTests() { m_lastReply.clear(); }

    private:
        void Open();
        void Broadcast(bool query, bool goodbye, bool asleep);
        void SendTo(const Beacon& beacon, uint32_t address);
        void AnnounceBurst();
        void ScheduleKeepalive();
        void OnDatagram();
        void SendReply(uint32_t address);
        Beacon Own() const;

        BeaconHeard m_heard;
        DiscoverySettings m_settings;
        std::shared_ptr<int> m_alive{std::make_shared<int>(0)};
        std::vector<Iface> m_ifaces;
        GSocket* m_udp{};
        GSource* m_source{};
        guint m_keepalive{};
        gulong m_networkSignal{};
        unsigned m_burstGeneration{};
        bool m_goodbyeSent{};
        std::map<std::string, double> m_lastReply;
    };
}
