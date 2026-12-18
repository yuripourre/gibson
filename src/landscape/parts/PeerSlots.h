#pragma once

#include "Peer.h"

#include <string>
#include <vector>

namespace Gibson
{
    // Which door each other computer stands at: paired computers first, then
    // those only heard of, kept at their place while the computer is there.
    // This computer has none: its own district shows it.
    class PeerSlots
    {
    public:
        static constexpr size_t MaxDoors = 8;

        // Fingerprints in the order new doors take free places.
        static std::vector<std::string> Order(const std::vector<PeerView>& peers);

        void Set(std::vector<PeerView> peers);
        // The fingerprint at each place (empty when free).
        const std::vector<std::string>& Slots() const { return m_slots; }
        const std::vector<PeerView>& Peers() const { return m_peers; }
        // The computer at a place; null when the place is free (or past the end).
        const PeerView* At(size_t slot) const;
        // Where that computer's island stands (false when it has no place here).
        bool Place(const std::string& fingerprint, float x, float z);

    private:
        std::vector<PeerView> m_peers;
        std::vector<std::string> m_slots;
    };
}
