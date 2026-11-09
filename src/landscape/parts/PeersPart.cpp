#include "PeersPart.h"

#include "DoorBuilder.h"
#include "IslandBuilder.h"
#include "Theme.h"

#include <glib.h>

namespace Gibson
{
    std::map<std::string, Vec3> PeersPart::WireAnchors(const District& district) const
    {
        std::map<std::string, Vec3> anchors;
        for (size_t slot = 0; slot < m_slots.Slots().size(); ++slot)
        {
            const PeerView* peer = m_slots.At(slot);
            if (peer != nullptr && !peer->self && !peer->address.empty())
            {
                anchors[peer->address] = IslandCenter(district, slot, PeerSlots::MaxDoors);
            }
        }
        return anchors;
    }

    void PeersPart::Update(const SystemSnapshot&, LandContext& context)
    {
        context.peerWireAnchors = WireAnchors(context.district);
    }

    bool PeersPart::SetDrop(const std::string& fingerprint, bool accepted, const std::string& hint)
    {
        if (fingerprint == m_dropFingerprint && accepted == m_dropAccepted && hint == m_dropHint)
        {
            return false;
        }
        m_dropFingerprint = fingerprint;
        m_dropAccepted = accepted;
        m_dropHint = hint;
        return true;
    }

    void PeersPart::Build(LandContext& context, LandGeometry& out) const
    {
        const Palette& palette = PaletteFor(context.dark);
        const Signals& signals = SignalsFor(context.dark);
        // Circuits run after this part: they take the wires' ends from here.
        context.peerWireAnchors = WireAnchors(context.district);
        const double now = static_cast<double>(g_get_real_time()) / G_USEC_PER_SEC;
        for (size_t slot = 0; slot < m_slots.Slots().size(); ++slot)
        {
            const PeerView* found = m_slots.At(slot);
            if (found == nullptr || found->self)
            {
                continue;
            }
            const PeerView& peer = *found;
            const bool lit = Reachable(peer);
            const Vec3 island = IslandCenter(context.district, slot, PeerSlots::MaxDoors);
            const std::string target = lit || !peer.paired ? ShareScheme + peer.fingerprint : std::string();
            const std::string detail = PeerDetail(peer, now);
            DoorDrop drop;
            drop.dropping = !m_dropFingerprint.empty() && peer.fingerprint == m_dropFingerprint;
            drop.welcome = drop.dropping && m_dropAccepted;
            drop.hint = m_dropHint;
            // Each island has its door at the front edge.
            BuildDoor(peer, island.x, IslandFrontEdge(island), lit, target, detail, drop, palette, signals, TextColorsFor(context.dark), out);
            BuildIsland(peer, island.x, island.z, lit, target, detail, signals, context.dark, context.services, out);
        }
    }
}
