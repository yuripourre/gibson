#pragma once

#include "LandPart.h"
#include "PeerSlots.h"
#include "PeerText.h"

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace Gibson
{
    // The other computers running Gibson on the network, each an island in
    // front of the disk wall: a pad with its CPU prism, memory block and disk
    // blocks like this machine's, in stone while it is off or out of reach,
    // and a door at the front edge that pairs, browses and takes dropped
    // files. This computer shows none: its own district is it. Islands start
    // in a row (PeerSlots) and can be dragged anywhere; a saved place sticks.
    // The island from IslandBuilder and the door from DoorBuilder; what they
    // say from PeerText.
    class PeersPart : public LandPart
    {
    public:
        static constexpr size_t MaxDoors = PeerSlots::MaxDoors;

        void Set(std::vector<PeerView> peers);
        // Files are being dragged over this door (`accepted`: it would take
        // them, `hint` says what a drop does or why not). Empty clears it.
        // Returns whether anything changed.
        bool SetDrop(const std::string& fingerprint, bool accepted, const std::string& hint);
        // The same, for the screen that shows a picture or a video.
        bool SetShowDrop(const std::string& fingerprint, bool accepted, const std::string& hint);
        // A still of what that screen is showing (`path` empty: the panel is dark again).
        bool SetShowPreview(const std::string& fingerprint, const std::string& path);
        void Update(const SystemSnapshot&, LandContext& context) override;
        void Build(LandContext& context, LandGeometry& out) const override;
        bool NeedsSnapshot() const override { return false; }
        // A busy worker figure bobs while the window shows.
        bool ChangesOverTime(const LandContext& context, float now) const override;
        Motion MotionAt(const LandContext& context, float now) const override;

        // Fingerprints in the order new doors take free places.
        static std::vector<std::string> Order(const std::vector<PeerView>& peers) { return PeerSlots::Order(peers); }
        // The fingerprint at each place (empty when free).
        const std::vector<std::string>& Slots() const { return m_slots.Slots(); }

        // The pointer is over this worker figure (its gibson-worker:// uri; empty:
        // none) since `now`: it rises out of its hat, and the one left sinks back.
        void SetHoveredWorker(const std::string& uri, float now);
        // How far the figure at `uri` is out of its hat at `now` (0..1, past 1 while it pops up).
        float Raised(const std::string& uri, float now) const;

        // The island of each computer with a known address, by that address.
        std::map<std::string, Vec3> WireAnchors(const District& district) const;
        // The bus to each of them, by address, from this computer's pad to the island's door.
        std::map<std::string, WirePath> WirePaths(const District& district) const;
        // Where the port plates and the plug of each of them stand, by address, and where its wires leave this pad and turn.
        std::map<std::string, PeerPlates> PlateAnchors(const District& district) const;
        // Where that computer's island stands now (null when it has none).
        std::optional<Vec3> IslandOf(const std::string& fingerprint, const District& district) const;
        // Dragging an island: keeps its place through peer updates until End.
        bool BeginIslandDrag(const std::string& fingerprint, const District& district);
        void MoveIslandDrag(float x, float z);
        void EndIslandDrag();
        bool DraggingIsland() const { return !m_dragFingerprint.empty(); }

    private:
        Vec3 IslandAt(size_t slot, const PeerView& peer, const District& district) const;
        // A figure on its way out of its hat or back in.
        struct Rise
        {
            float from{};
            float to{};
            float since{};
        };
        bool Rising(float now) const;

        PeerSlots m_slots;
        std::string m_hoveredWorker;
        std::map<std::string, Rise> m_rises;
        std::string m_dropFingerprint;
        bool m_dropAccepted{};
        std::string m_dropHint;
        std::string m_showFingerprint;
        bool m_showAccepted{};
        std::string m_showHint;
        // A still painted on that computer's screen, by fingerprint.
        std::map<std::string, std::string> m_showPreviews;
        // While an island is dragged: its place overrides peer updates.
        std::string m_dragFingerprint;
        float m_dragX{};
        float m_dragZ{};
    };
}
