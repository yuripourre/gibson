#include "PeerSlots.h"

#include "LandParts.h"

#include <algorithm>

namespace Gibson
{
    std::vector<std::string> PeerSlots::Order(const std::vector<PeerView>& peers)
    {
        std::vector<const PeerView*> sorted;
        for (const PeerView& peer : peers)
        {
            sorted.push_back(&peer);
        }
        const auto rank = [](const PeerView& peer) { return peer.self ? 0 : peer.paired ? 1 : 2; };
        std::stable_sort(sorted.begin(), sorted.end(), [&](const PeerView* a, const PeerView* b) {
            if (rank(*a) != rank(*b))
            {
                return rank(*a) < rank(*b);
            }
            return a->name < b->name;
        });
        std::vector<std::string> order;
        for (const PeerView* peer : sorted)
        {
            order.push_back(peer->fingerprint);
        }
        return order;
    }

    void PeerSlots::Set(std::vector<PeerView> peers)
    {
        m_peers = std::move(peers);
        // This computer has no island or door: its own district shows it.
        std::vector<std::string> order = Order(m_peers);
        std::erase_if(order, [&](const std::string& fingerprint) {
            return std::any_of(m_peers.begin(), m_peers.end(), [&](const PeerView& p) { return p.self && p.fingerprint == fingerprint; });
        });
        AssignSlots(m_slots, order, MaxDoors);
    }

    const PeerView* PeerSlots::At(size_t slot) const
    {
        if (slot >= m_slots.size() || m_slots[slot].empty())
        {
            return nullptr;
        }
        const auto found = std::find_if(m_peers.begin(), m_peers.end(), [&](const PeerView& p) { return p.fingerprint == m_slots[slot]; });
        return found == m_peers.end() ? nullptr : &*found;
    }

    bool PeerSlots::Place(const std::string& fingerprint, float x, float z)
    {
        for (PeerView& peer : m_peers)
        {
            if (!peer.self && peer.fingerprint == fingerprint)
            {
                peer.hasIsland = true;
                peer.islandX = x;
                peer.islandZ = z;
                return true;
            }
        }
        return false;
    }
}
