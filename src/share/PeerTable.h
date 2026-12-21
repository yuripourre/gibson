#pragma once

// Who is out there and in what state: the pure heart of presence. Time is
// passed in (seconds), so the tests drive it with a fake clock.

#include "Peer.h"
#include "Wire.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace Gibson
{
    // How long things take, in seconds.
    struct PresenceTiming
    {
        // Beacons while idle, and how many missed ones remove an unpaired door.
        double keepalive{30};
        int missedBeacons{3};
        // A remembered peer shows as "Looking" this long at startup, or after
        // a beacon, before it counts as unreachable.
        double grace{8};
        // The higher fingerprint dials only after the lower one had this long.
        double fallbackDial{6};
        double dialBackoffFirst{4};
        double dialBackoffMax{60};
    };

    struct KnownPeer
    {
        std::string fingerprint;
        std::string name;
        std::string address;
        double lastSeen{};
        // The account Gibson runs as there, which ssh logs in as (empty: ssh's own choice).
        std::string user;
        // The port its ssh listens on (0: not known yet, so it cannot be dialed until it is heard).
        uint16_t port{};
        // Where its island stands in the landscape (false: the default row place).
        bool hasIsland{};
        float islandX{};
        float islandZ{};
        // Its island is pinned: it cannot be dragged until it is unlocked.
        bool locked{};
    };

    class PeerTable
    {
    public:
        explicit PeerTable(PresenceTiming timing = {})
            : m_timing{timing}
        {
        }

        void SetSelf(const std::string& fingerprint) { m_self = fingerprint; }
        // How many unpaired machines one address may stand for, and in all (a
        // flood of made-up fingerprints cannot fill the row or the memory).
        void SetLimits(int unpairedPerAddress, int unpairedTotal)
        {
            m_perAddress = unpairedPerAddress;
            m_unpairedTotal = unpairedTotal;
        }
        bool Knows(const std::string& fingerprint) const { return m_peers.count(fingerprint) > 0; }
        const std::string& Self() const { return m_self; }

        // Remembered peers show as Looking from `now`.
        void Remember(const KnownPeer& peer, double now);
        void MarkPaired(const std::string& fingerprint, const std::string& name, double now);
        void Forget(const std::string& fingerprint);

        // A beacon from `address` (host order). Returns whether the view changed.
        bool OnBeacon(const Beacon& beacon, uint32_t address, double now);
        // The link is up from `address`, as the connection says (empty: unknown).
        // That address is the peer's from now on, and while the link lasts no beacon
        // moves it: anyone can send a beacon with any fingerprint in it.
        bool OnLinkUp(const std::string& fingerprint, double now, const std::string& address = {});
        // The control connection ended without a goodbye.
        bool OnLinkDown(const std::string& fingerprint, double now);
        bool OnGoodbye(const std::string& fingerprint, bool asleep, double now);
        bool OnDialStarted(const std::string& fingerprint);
        bool OnDialFailed(const std::string& fingerprint, double now);
        bool OnStats(const std::string& fingerprint, const PeerStats& stats, double now);
        // Timeouts. Returns whether the view changed.
        // `frozen`, when given, gets the paired computers whose link is up but whose program has gone
        // silent: the caller cuts those links, so the next dial makes a fresh one.
        bool Tick(double now, std::vector<std::string>* frozen = nullptr);

        // Paired peers whose control connection should be dialed now.
        std::vector<std::string> DialCandidates(double now) const;
        bool Paired(const std::string& fingerprint) const;
        // Where to connect: the address and ssh port last heard.
        bool Where(const std::string& fingerprint, std::string& address, uint16_t& port) const;
        // The account to log in as there, as last heard (empty: unknown).
        std::string UserOf(const std::string& fingerprint) const;
        std::string NameOf(const std::string& fingerprint) const;
        // The peers to remember in peers.ini.
        std::vector<KnownPeer> Known() const;
        // Where its island stands; remembered for paired computers.
        bool SetIslandPlace(const std::string& fingerprint, float x, float z);
        // Pins its island in place (or lets it be dragged again); remembered for paired computers.
        bool SetIslandLocked(const std::string& fingerprint, bool locked);

        // Doors in order: paired (by name), then unpaired (by name). Names that
        // clash gain a short fingerprint. Does not include this machine.
        std::vector<PeerView> Views() const;

    private:
        struct Peer
        {
            std::string fingerprint;
            std::string name;
            std::string address;
            uint16_t port{};
            std::string user;
            bool paired{};
            PeerState state{PeerState::Unpaired};
            // 0 when never.
            double lastBeacon{};
            // Heard announcing itself (a beacon, or an answer to an address probe), not only over its link.
            bool beaconed{};
            double lastSeen{};
            double lookingSince{};
            bool linked{};
            bool dialing{};
            double nextDial{};
            double backoff{};
            PeerStats stats;
            bool hasIsland{};
            float islandX{};
            float islandZ{};
            bool locked{};
        };

        Peer& Touch(const std::string& fingerprint);
        void Reset(Peer& peer, double now);

        PresenceTiming m_timing;
        int m_perAddress{1};
        int m_unpairedTotal{16};
        std::string m_self;
        std::map<std::string, Peer> m_peers;
    };
}
