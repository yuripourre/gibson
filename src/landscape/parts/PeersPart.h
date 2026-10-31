#pragma once

#include "LandPart.h"
#include "Peer.h"

#include <string>
#include <vector>

namespace Gibson
{
    // The other computers running Gibson on the network, each an island in a
    // row behind the wall: a pad with its CPU prism, memory block and disk
    // blocks like this machine's, in stone while it is off or out of reach,
    // and a door at the front edge that pairs, browses and takes dropped
    // files. This computer keeps a door of its own on the near bank across
    // from the interface lamps. Places are given in the order own first, then
    // paired, then those only heard of, and kept while the computer is there.
    class PeersPart : public LandPart
    {
    public:
        static constexpr size_t MaxDoors = 8;

        void Set(std::vector<PeerView> peers);
        // Files are being dragged over this door (`accepted`: it would take
        // them, `hint` says what a drop does or why not). Empty clears it.
        // Returns whether anything changed.
        bool SetDrop(const std::string& fingerprint, bool accepted, const std::string& hint);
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
        std::string m_dropFingerprint;
        bool m_dropAccepted{};
        std::string m_dropHint;
    };

    // The words for a door's state, and what it says on hover.
    std::string PeerStateText(const PeerView& peer);
    // "Sending 3 of 8".
    std::string SendingText(const PeerView& peer);
    std::string PeerDetail(const PeerView& peer, double now);
}
