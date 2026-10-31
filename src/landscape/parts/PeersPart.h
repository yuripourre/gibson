#pragma once

#include "LandPart.h"
#include "PeerSlots.h"
#include "PeerText.h"

#include <map>
#include <string>
#include <vector>

namespace Gibson
{
    // The other computers running Gibson on the network, each an island in a
    // row behind the wall: a pad with its CPU prism, memory block and disk
    // blocks like this machine's, in stone while it is off or out of reach,
    // and a door at the front edge that pairs, browses and takes dropped
    // files. This computer shows none: its own district is it. Which place
    // each computer has comes from PeerSlots; the island from IslandBuilder
    // and the door from DoorBuilder; what they say from PeerText.
    class PeersPart : public LandPart
    {
    public:
        static constexpr size_t MaxDoors = PeerSlots::MaxDoors;

        void Set(std::vector<PeerView> peers) { m_slots.Set(std::move(peers)); }
        // Files are being dragged over this door (`accepted`: it would take
        // them, `hint` says what a drop does or why not). Empty clears it.
        // Returns whether anything changed.
        bool SetDrop(const std::string& fingerprint, bool accepted, const std::string& hint);
        void Update(const SystemSnapshot&, LandContext& context) override;
        void Build(LandContext& context, LandGeometry& out) const override;
        bool NeedsSnapshot() const override { return false; }

        // Fingerprints in the order new doors take free places.
        static std::vector<std::string> Order(const std::vector<PeerView>& peers) { return PeerSlots::Order(peers); }
        // The fingerprint at each place (empty when free).
        const std::vector<std::string>& Slots() const { return m_slots.Slots(); }

        // The island of each computer with a known address, by that address.
        std::map<std::string, Vec3> WireAnchors(const District& district, float riverBack) const;

    private:
        PeerSlots m_slots;
        std::string m_dropFingerprint;
        bool m_dropAccepted{};
        std::string m_dropHint;
    };
}
