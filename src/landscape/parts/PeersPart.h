#pragma once

#include "LandPart.h"
#include "Peer.h"

#include <string>
#include <vector>

namespace Gibson
{
    // A door per computer running Gibson on the network, on the near bank
    // across from the interface lamps: this computer's own first, then the
    // paired ones, then those only heard of. A door keeps its place while it
    // is there. It is lit when the computer is on, grey when it is turned off
    // or out of reach; three gauges behind it show its CPU, memory and fullest
    // disk.
    class PeersPart : public LandPart
    {
    public:
        static constexpr size_t MaxDoors = 8;

        void Set(std::vector<PeerView> peers);
        void Update(const SystemSnapshot&, LandContext&) override {}
        void Build(LandContext& context, LandGeometry& out) const override;
        bool NeedsSnapshot() const override { return false; }

        // Fingerprints in the order new doors take free places.
        static std::vector<std::string> Order(const std::vector<PeerView>& peers);
        // The fingerprint at each place (empty when free).
        const std::vector<std::string>& Slots() const { return m_slots; }

    private:
        std::vector<PeerView> m_peers;
        std::vector<std::string> m_slots;
    };

    // The words for a door's state, and what it says on hover.
    std::string PeerStateText(const PeerView& peer);
    std::string PeerDetail(const PeerView& peer, double now);
}
