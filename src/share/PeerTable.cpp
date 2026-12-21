#include "PeerTable.h"

#include "DeviceName.h"
#include "Net.h"

#include <algorithm>

namespace Gibson
{
    PeerTable::Peer& PeerTable::Touch(const std::string& fingerprint)
    {
        Peer& peer = m_peers[fingerprint];
        peer.fingerprint = fingerprint;
        return peer;
    }

    void PeerTable::Remember(const KnownPeer& known, double now)
    {
        if (known.fingerprint == m_self || !ValidPeerId(known.fingerprint))
        {
            return;
        }
        Peer& peer = Touch(known.fingerprint);
        peer.paired = true;
        peer.name = WithoutHost(known.name);
        peer.address = known.address;
        peer.lastSeen = known.lastSeen;
        peer.user = known.user;
        peer.locked = known.locked;
        if (known.port != 0)
        {
            peer.port = known.port;
        }
        peer.state = PeerState::Looking;
        peer.lookingSince = now;
        if (known.hasIsland)
        {
            peer.hasIsland = true;
            peer.islandX = known.islandX;
            peer.islandZ = known.islandZ;
        }
    }

    void PeerTable::MarkPaired(const std::string& fingerprint, const std::string& name, double now)
    {
        Peer& peer = Touch(fingerprint);
        peer.paired = true;
        peer.name = WithoutHost(name);
        if (peer.state == PeerState::Unpaired)
        {
            peer.state = PeerState::Looking;
            peer.lookingSince = now;
        }
    }

    void PeerTable::Forget(const std::string& fingerprint)
    {
        const auto found = m_peers.find(fingerprint);
        if (found == m_peers.end())
        {
            return;
        }
        // Still on the network, so it is a stranger again.
        if (found->second.lastBeacon > 0)
        {
            found->second.paired = false;
            found->second.state = PeerState::Unpaired;
            found->second.linked = false;
            found->second.stats = {};
        }
        else
        {
            m_peers.erase(found);
        }
    }

    bool PeerTable::OnBeacon(const Beacon& beacon, uint32_t address, double now)
    {
        if (beacon.fingerprint == m_self)
        {
            return false;
        }
        const bool isNew = m_peers.find(beacon.fingerprint) == m_peers.end();
        if (isNew && !beacon.goodbye)
        {
            // A stranger takes a place only if its address and the row have room.
            const std::string text = FormatIpv4(address);
            int fromAddress = 0, unpaired = 0;
            for (const auto& [fingerprint, other] : m_peers)
            {
                if (!other.paired)
                {
                    ++unpaired;
                    fromAddress += other.address == text ? 1 : 0;
                }
            }
            if (fromAddress >= m_perAddress || unpaired >= m_unpairedTotal)
            {
                return false;
            }
        }
        Peer& peer = Touch(beacon.fingerprint);
        if (beacon.goodbye)
        {
            // Only a peer's own connection can say a paired one is gone, and only
            // the address an unpaired one was heard from can take it off the row.
            if (!peer.paired && (isNew || peer.address == FormatIpv4(address)))
            {
                m_peers.erase(beacon.fingerprint);
                return !isNew;
            }
            return false;
        }
        const PeerState before = peer.state;
        const std::string nameBefore = peer.name;
        if (peer.paired && peer.linked && !peer.address.empty() && peer.address != FormatIpv4(address))
        {
            // A beacon in its name from elsewhere while its own link is up: not it.
            return false;
        }
        peer.lastBeacon = now;
        peer.beaconed = true;
        peer.address = FormatIpv4(address);
        peer.port = beacon.port;
        if (!beacon.user.empty())
        {
            peer.user = beacon.user;
        }
        if (!peer.paired)
        {
            peer.name = WithoutHost(beacon.name);
            peer.state = PeerState::Unpaired;
        }
        else if (!peer.linked && peer.state != PeerState::Looking && peer.state != PeerState::CannotConnect)
        {
            // Back from off, asleep or unreachable: a connection is on its way.
            peer.state = PeerState::Looking;
            peer.lookingSince = now;
        }
        else if (peer.linked && peer.state == PeerState::Unreachable)
        {
            // Its program was stuck, not its machine: the link never dropped.
            peer.state = PeerState::Online;
        }
        return isNew || before != peer.state || nameBefore != peer.name;
    }

    bool PeerTable::OnLinkUp(const std::string& fingerprint, double now, const std::string& address)
    {
        const auto found = m_peers.find(fingerprint);
        if (found == m_peers.end() || !found->second.paired)
        {
            return false;
        }
        Peer& peer = found->second;
        // An IPv4 peer reaching a dual-stack socket shows as ::ffff:a.b.c.d.
        const std::string plain = address.rfind("::ffff:", 0) == 0 ? address.substr(7) : address;
        const bool moved = !plain.empty() && plain != peer.address;
        if (!plain.empty())
        {
            peer.address = plain;
        }
        peer.linked = true;
        peer.dialing = false;
        peer.backoff = 0;
        peer.lastSeen = now;
        // A link is a sign of life too; silence is counted from here.
        peer.lastBeacon = std::max(peer.lastBeacon, now);
        const bool changed = peer.state != PeerState::Online || moved;
        peer.state = PeerState::Online;
        return changed;
    }

    bool PeerTable::OnLinkDown(const std::string& fingerprint, double now)
    {
        const auto found = m_peers.find(fingerprint);
        if (found == m_peers.end())
        {
            return false;
        }
        Peer& peer = found->second;
        peer.linked = false;
        peer.dialing = false;
        peer.lastSeen = now;
        if (peer.state == PeerState::Off || peer.state == PeerState::Asleep)
        {
            return false;
        }
        const bool changed = peer.state != PeerState::Unreachable;
        peer.state = PeerState::Unreachable;
        return changed;
    }

    bool PeerTable::OnGoodbye(const std::string& fingerprint, bool asleep, double now)
    {
        const auto found = m_peers.find(fingerprint);
        if (found == m_peers.end() || !found->second.paired)
        {
            return false;
        }
        Peer& peer = found->second;
        peer.lastSeen = now;
        peer.lastBeacon = 0;
        const PeerState next = asleep ? PeerState::Asleep : PeerState::Off;
        const bool changed = peer.state != next;
        peer.state = next;
        return changed;
    }

    bool PeerTable::OnDialStarted(const std::string& fingerprint)
    {
        const auto found = m_peers.find(fingerprint);
        if (found == m_peers.end())
        {
            return false;
        }
        found->second.dialing = true;
        return false;
    }

    bool PeerTable::OnDialFailed(const std::string& fingerprint, double now)
    {
        const auto found = m_peers.find(fingerprint);
        if (found == m_peers.end())
        {
            return false;
        }
        Peer& peer = found->second;
        peer.dialing = false;
        peer.backoff = peer.backoff == 0 ? m_timing.dialBackoffFirst : std::min(peer.backoff * 2, m_timing.dialBackoffMax);
        peer.nextDial = now + peer.backoff;
        if (peer.state == PeerState::Off || peer.state == PeerState::Asleep)
        {
            return false;
        }
        // We hear it but cannot connect: a firewall, rather than a machine that is off.
        const PeerState next = peer.lastBeacon > 0 && now - peer.lastBeacon < m_timing.keepalive * m_timing.missedBeacons ? PeerState::CannotConnect
                                                                                                                            : PeerState::Unreachable;
        const bool changed = peer.state != next;
        peer.state = next;
        return changed;
    }

    bool PeerTable::OnStats(const std::string& fingerprint, const PeerStats& stats, double now)
    {
        const auto found = m_peers.find(fingerprint);
        if (found == m_peers.end() || !found->second.paired)
        {
            return false;
        }
        found->second.lastSeen = now;
        PeerStats next = stats;
        next.known = true;
        const bool changed = !(found->second.stats == next);
        found->second.stats = std::move(next);
        return changed;
    }

    bool PeerTable::Tick(double now, std::vector<std::string>* frozen)
    {
        bool changed = false;
        const double expiry = m_timing.keepalive * m_timing.missedBeacons * 1.2;
        for (auto it = m_peers.begin(); it != m_peers.end();)
        {
            Peer& peer = it->second;
            if (!peer.paired)
            {
                if (now - peer.lastBeacon > expiry)
                {
                    it = m_peers.erase(it);
                    changed = true;
                    continue;
                }
            }
            else if (!peer.linked && peer.state == PeerState::Looking && now - peer.lookingSince > m_timing.grace && !peer.dialing)
            {
                peer.state = PeerState::Unreachable;
                changed = true;
            }
            else if (peer.linked && peer.beaconed && peer.state == PeerState::Online && now - peer.lastBeacon > expiry)
            {
                // (A computer that reached us from another network is never heard
                // but over its link: the link alone says it is there.)
                // The connection answers (the kernel does that) but the program
                // beacons no more: frozen, or stopped.
                peer.state = PeerState::Unreachable;
                changed = true;
                if (frozen != nullptr)
                {
                    frozen->push_back(it->first);
                }
            }
            else if (peer.state == PeerState::CannotConnect && now - peer.lastBeacon > expiry)
            {
                peer.state = PeerState::Unreachable;
                changed = true;
            }
            ++it;
        }
        return changed;
    }

    std::vector<std::string> PeerTable::DialCandidates(double now) const
    {
        std::vector<std::string> result;
        for (const auto& [fingerprint, peer] : m_peers)
        {
            if (!peer.paired || peer.linked || peer.dialing || peer.address.empty() || peer.port == 0 || now < peer.nextDial)
            {
                continue;
            }
            if (peer.state == PeerState::Off || peer.state == PeerState::Asleep)
            {
                continue;
            }
            // The lower fingerprint dials; the other one waits, then tries too.
            const bool myTurn = m_self < fingerprint || now - peer.lookingSince >= m_timing.fallbackDial;
            if (myTurn)
            {
                result.push_back(fingerprint);
            }
        }
        return result;
    }

    bool PeerTable::Paired(const std::string& fingerprint) const
    {
        const auto found = m_peers.find(fingerprint);
        return found != m_peers.end() && found->second.paired;
    }

    bool PeerTable::Where(const std::string& fingerprint, std::string& address, uint16_t& port) const
    {
        const auto found = m_peers.find(fingerprint);
        if (found == m_peers.end() || found->second.address.empty() || found->second.port == 0)
        {
            return false;
        }
        address = found->second.address;
        port = found->second.port;
        return true;
    }

    std::string PeerTable::UserOf(const std::string& fingerprint) const
    {
        const auto found = m_peers.find(fingerprint);
        return found == m_peers.end() ? std::string{} : found->second.user;
    }

    std::string PeerTable::NameOf(const std::string& fingerprint) const
    {
        const auto found = m_peers.find(fingerprint);
        return found == m_peers.end() ? std::string{} : found->second.name;
    }

    std::vector<KnownPeer> PeerTable::Known() const
    {
        std::vector<KnownPeer> result;
        for (const auto& [fingerprint, peer] : m_peers)
        {
            if (peer.paired)
            {
                result.push_back(
                    {fingerprint, peer.name, peer.address, peer.lastSeen, peer.user, peer.port, peer.hasIsland, peer.islandX, peer.islandZ, peer.locked});
            }
        }
        return result;
    }

    bool PeerTable::SetIslandPlace(const std::string& fingerprint, float x, float z)
    {
        if (fingerprint == m_self || !ValidPeerId(fingerprint))
        {
            return false;
        }
        const auto found = m_peers.find(fingerprint);
        if (found == m_peers.end())
        {
            return false;
        }
        found->second.hasIsland = true;
        found->second.islandX = x;
        found->second.islandZ = z;
        return true;
    }

    bool PeerTable::SetIslandLocked(const std::string& fingerprint, bool locked)
    {
        if (fingerprint == m_self || !ValidPeerId(fingerprint))
        {
            return false;
        }
        const auto found = m_peers.find(fingerprint);
        if (found == m_peers.end())
        {
            return false;
        }
        found->second.locked = locked;
        return true;
    }

    std::vector<PeerView> PeerTable::Views() const
    {
        std::vector<PeerView> views;
        for (const auto& [fingerprint, peer] : m_peers)
        {
            PeerView view;
            view.fingerprint = fingerprint;
            view.name = peer.name;
            view.address = peer.address;
            view.port = peer.port;
            view.user = peer.user;
            view.state = peer.paired && peer.state == PeerState::Unpaired ? PeerState::Looking : peer.state;
            view.paired = peer.paired;
            view.lastSeen = peer.lastSeen;
            view.stats = peer.stats;
            view.hasIsland = peer.hasIsland;
            view.islandX = peer.islandX;
            view.islandZ = peer.islandZ;
            view.locked = peer.locked;
            views.push_back(std::move(view));
        }
        std::stable_sort(views.begin(), views.end(), [](const PeerView& a, const PeerView& b) {
            if (a.paired != b.paired)
            {
                return a.paired;
            }
            return a.name != b.name ? a.name < b.name : a.fingerprint < b.fingerprint;
        });
        std::map<std::string, int> uses;
        for (const PeerView& view : views)
        {
            ++uses[view.name];
        }
        for (PeerView& view : views)
        {
            if (uses[view.name] > 1)
            {
                view.name += " " + ShortPeerId(view.fingerprint);
            }
        }
        return views;
    }
}
