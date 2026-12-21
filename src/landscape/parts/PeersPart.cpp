#include "PeersPart.h"

#include "DoorBuilder.h"
#include "IslandBuilder.h"
#include "Obelisk.h"
#include "Station.h"
#include "Theme.h"
#include "WorkersBuilder.h"

#include <glib.h>

#include <algorithm>
#include <cmath>

namespace Gibson
{
    Vec3 PeersPart::IslandAt(size_t slot, const PeerView& peer, const District& district) const
    {
        if (!m_dragFingerprint.empty() && peer.fingerprint == m_dragFingerprint)
        {
            return {m_dragX, 0, m_dragZ};
        }
        if (peer.hasIsland)
        {
            return {peer.islandX, 0, peer.islandZ};
        }
        return IslandCenter(district, slot, PeerSlots::MaxDoors);
    }

    void PeersPart::Set(std::vector<PeerView> peers)
    {
        if (!m_dragFingerprint.empty())
        {
            for (PeerView& peer : peers)
            {
                if (peer.fingerprint == m_dragFingerprint)
                {
                    peer.hasIsland = true;
                    peer.islandX = m_dragX;
                    peer.islandZ = m_dragZ;
                }
            }
        }
        m_slots.Set(std::move(peers));
    }

    std::optional<Vec3> PeersPart::IslandOf(const std::string& fingerprint, const District& district) const
    {
        for (size_t slot = 0; slot < m_slots.Slots().size(); ++slot)
        {
            const PeerView* peer = m_slots.At(slot);
            if (peer != nullptr && peer->fingerprint == fingerprint)
            {
                return IslandAt(slot, *peer, district);
            }
        }
        return std::nullopt;
    }

    bool PeersPart::BeginIslandDrag(const std::string& fingerprint, const District& district)
    {
        const auto at = IslandOf(fingerprint, district);
        if (!at)
        {
            return false;
        }
        m_dragFingerprint = fingerprint;
        m_dragX = at->x;
        m_dragZ = at->z;
        return true;
    }

    void PeersPart::MoveIslandDrag(float x, float z)
    {
        if (m_dragFingerprint.empty())
        {
            return;
        }
        m_dragX = x;
        m_dragZ = z;
        m_slots.Place(m_dragFingerprint, x, z);
    }

    void PeersPart::EndIslandDrag()
    {
        m_dragFingerprint.clear();
    }

    std::map<std::string, Vec3> PeersPart::WireAnchors(const District& district) const
    {
        std::map<std::string, Vec3> anchors;
        for (size_t slot = 0; slot < m_slots.Slots().size(); ++slot)
        {
            const PeerView* peer = m_slots.At(slot);
            if (peer != nullptr && !peer->self && !peer->address.empty())
            {
                anchors[peer->address] = IslandAt(slot, *peer, district);
            }
        }
        return anchors;
    }

    void PeersPart::Update(const SystemSnapshot&, LandContext& context)
    {
        context.peerWireAnchors = WireAnchors(context.district);
        context.peerWirePaths = WirePaths(context.district);
        context.peerPlates = PlateAnchors(context.district);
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

    bool PeersPart::SetShowDrop(const std::string& fingerprint, bool accepted, const std::string& hint)
    {
        if (fingerprint == m_showFingerprint && accepted == m_showAccepted && hint == m_showHint)
        {
            return false;
        }
        m_showFingerprint = fingerprint;
        m_showAccepted = accepted;
        m_showHint = hint;
        return true;
    }

    bool PeersPart::SetShowPreview(const std::string& fingerprint, const std::string& path)
    {
        if (path.empty())
        {
            return m_showPreviews.erase(fingerprint) > 0;
        }
        const auto existing = m_showPreviews.find(fingerprint);
        if (existing != m_showPreviews.end() && existing->second == path)
        {
            return false;
        }
        m_showPreviews[fingerprint] = path;
        return true;
    }

    namespace
    {
        // A row of worker figures toward the front left of an island, clear of
        // the door and the station pieces, and well behind the port plates.
        constexpr float IslandWorkerX = -2.35f;
        // As far back as the row goes clear of the CPU's pyramid, a good step behind the plates.
        constexpr float IslandWorkerZ = 0.3f;
        constexpr float IslandWorkerStep = 0.7f;
        constexpr float IslandWorkerHeight = 0.55f;
        // This computer's own row, on its pad the same way: front left, standing
        // on the pad, in front of the port plates so it does not cover them.
        constexpr float LocalWorkerX = -3.8f;
        constexpr float LocalWorkerZ = 1.55f;
        // The bus from this computer's pad to each island.
        constexpr float BusWidth = 0.045f;
        constexpr float BusLanePitch = 0.3f;
        constexpr float BusTurnNear = 0.5f;
        constexpr float BusTurnSpan = 2.0f;
        constexpr float BusAlpha = 0.4f;
        constexpr float BusAwayAlpha = 0.15f;

        // The row the wires to `island` turn along, past both ends.
        float BusTurn(const District& district, const Vec3& island, float lane)
        {
            const float middle = static_cast<float>(PeerSlots::MaxDoors - 1) / 2.0f;
            const float sz = LocalStationCenter(district).z - LocalScale().padDepth / 2;
            return std::max(sz, IslandFrontEdge(island)) + BusTurnNear + BusTurnSpan * std::fabs(lane) / middle;
        }

        // From the back of this computer's pad to the front of `island`, in
        // right angles like a board's traces. `lane` spreads the starts so
        // traces leave the pad in parallel; a wider lane turns sooner so
        // neighbouring traces stay clear of each other.
        WirePath BusPath(const District& district, const Vec3& island, float lane)
        {
            const Vec3 station = LocalStationCenter(district);
            const float sx = station.x + lane * BusLanePitch;
            const float sz = station.z - LocalScale().padDepth / 2;
            const float ez = IslandFrontEdge(island);
            return {{{sx, 0, sz}, {sx, 0, BusTurn(district, island, lane)}, {island.x, 0, BusTurn(district, island, lane)}, {island.x, 0, ez}}};
        }

        float LaneOf(size_t slot)
        {
            const float middle = static_cast<float>(PeerSlots::MaxDoors - 1) / 2.0f;
            return static_cast<float>(slot) - middle;
        }

        void BuildBus(const LandContext& context, const Vec3& island, size_t slot, bool lit, LandGeometry& out)
        {
            const Vec3 color = SignalsFor(context.dark).trace;
            const float alpha = lit ? BusAlpha : BusAwayAlpha;
            AddPolyline(out, BusPath(context.district, island, LaneOf(slot)).points, BusWidth, FlowKind::Trace, color, alpha);
        }
    }

    std::map<std::string, WirePath> PeersPart::WirePaths(const District& district) const
    {
        std::map<std::string, WirePath> paths;
        for (size_t slot = 0; slot < m_slots.Slots().size(); ++slot)
        {
            const PeerView* peer = m_slots.At(slot);
            if (peer != nullptr && !peer->self && !peer->address.empty())
            {
                paths[peer->address] = BusPath(district, IslandAt(slot, *peer, district), LaneOf(slot));
            }
        }
        return paths;
    }

    std::map<std::string, PeerPlates> PeersPart::PlateAnchors(const District& district) const
    {
        std::map<std::string, PeerPlates> plates;
        for (size_t slot = 0; slot < m_slots.Slots().size(); ++slot)
        {
            const PeerView* peer = m_slots.At(slot);
            if (peer == nullptr || peer->self || peer->address.empty())
            {
                continue;
            }
            const Vec3 island = IslandAt(slot, *peer, district);
            const float lane = LaneOf(slot);
            PeerPlates entry;
            entry.startX = LocalStationCenter(district).x + lane * BusLanePitch;
            entry.turn = BusTurn(district, island, lane);
            entry.plug = IslandPlugPlace(island);
            // The same plates as the island builds: the ones told, as many as fit.
            if (Reachable(*peer) && peer->stats.known)
            {
                const size_t count = std::min(peer->stats.ports.size(), IslandMaxPorts);
                for (size_t i = 0; i < count; ++i)
                {
                    entry.plates.push_back({peer->stats.ports[i].port, IslandPortPlace(island, i, count, peer->show)});
                }
            }
            plates[peer->address] = std::move(entry);
        }
        return plates;
    }

    namespace
    {
        // How long a hovered worker takes to come out of its hat, and to go back in.
        constexpr float RiseSeconds = 0.45f;
        constexpr float SinkSeconds = 0.3f;
        // How far past standing the pop overshoots (ease-out-back).
        constexpr float PopOvershoot = 1.7f;

        float PopOut(float t)
        {
            const float u = t - 1;
            return 1 + (PopOvershoot + 1) * u * u * u + PopOvershoot * u * u;
        }

        // Where a figure keeps to on a pad from `minX` to `maxX` and `depth` deep around `z`: not at its very edge.
        FigureBounds PadBounds(float minX, float maxX, float z, float depth)
        {
            constexpr float Edge = 0.45f;
            return {minX + Edge, maxX - Edge, z - depth / 2 + Edge, z + depth / 2 - Edge, true};
        }

        float SmoothIn(float t)
        {
            return t * t * (3 - 2 * t);
        }
    }

    void PeersPart::SetHoveredWorker(const std::string& uri, float now)
    {
        if (uri == m_hoveredWorker)
        {
            return;
        }
        // Each starts from where it is now, so a quick in-and-out does not jump.
        if (!m_hoveredWorker.empty())
        {
            m_rises[m_hoveredWorker] = {std::clamp(Raised(m_hoveredWorker, now), 0.0f, 1.0f), 0, now};
        }
        if (!uri.empty())
        {
            m_rises[uri] = {std::clamp(Raised(uri, now), 0.0f, 1.0f), 1, now};
        }
        m_hoveredWorker = uri;
        std::erase_if(m_rises, [&](const auto& entry) {
            return entry.second.to == 0 && entry.first != m_hoveredWorker && now - entry.second.since >= SinkSeconds && entry.first != uri;
        });
    }

    float PeersPart::Raised(const std::string& uri, float now) const
    {
        const auto found = m_rises.find(uri);
        if (found == m_rises.end())
        {
            return 0;
        }
        const Rise& rise = found->second;
        const bool up = rise.to > rise.from;
        const float t = std::clamp((now - rise.since) / (up ? RiseSeconds : SinkSeconds), 0.0f, 1.0f);
        return rise.from + (rise.to - rise.from) * (up ? PopOut(t) : SmoothIn(t));
    }

    bool PeersPart::Rising(float now) const
    {
        return std::any_of(m_rises.begin(), m_rises.end(), [&](const auto& entry) {
            const Rise& rise = entry.second;
            return now - rise.since < (rise.to > rise.from ? RiseSeconds : SinkSeconds);
        });
    }

    bool PeersPart::ChangesOverTime(const LandContext& context, float now) const
    {
        return context.hasArea && (Rising(now) || context.FiguresMove() || std::any_of(m_slots.Peers().begin(), m_slots.Peers().end(), [](const PeerView& peer) {
            return Reachable(peer) && (AnyWorkerBusy(peer) || PeerUpdating(peer) || (peer.celsius > 0 && HeatOf(peer.celsius) >= 0.9f));
        }));
    }

    Motion PeersPart::MotionAt(const LandContext& context, float now) const
    {
        if (!context.hasArea)
        {
            return Motion::None;
        }
        // A worker popping out of its hat moves fast; one at work only bobs, and a pad being updated breathes.
        return Rising(now) || context.FiguresMove() ? Motion::Smooth : ChangesOverTime(context, now) ? Motion::Heartbeat : Motion::None;
    }

    void PeersPart::Build(LandContext& context, LandGeometry& out) const
    {
        const Signals& signals = SignalsFor(context.dark);
        // Circuits run after this part: they take the wires' ends from here.
        context.peerWireAnchors = WireAnchors(context.district);
        context.peerWirePaths = WirePaths(context.district);
        context.peerPlates = PlateAnchors(context.district);
        const double now = static_cast<double>(g_get_real_time()) / G_USEC_PER_SEC;
        const auto raised = [&](const std::string& uri) { return Raised(uri, context.now); };
        for (size_t slot = 0; slot < m_slots.Slots().size(); ++slot)
        {
            const PeerView* found = m_slots.At(slot);
            if (found == nullptr || found->self)
            {
                continue;
            }
            const PeerView& peer = *found;
            const bool lit = Reachable(peer);
            const Vec3 island = IslandAt(slot, peer, context.district);
            // Always addressable so the island can be dragged; OpenDoor still
            // refuses a paired computer that is out of reach.
            const std::string target = ShareScheme + peer.fingerprint;
            const std::string detail = PeerDetail(peer, now);
            DoorDrop drop;
            drop.dropping = !m_dropFingerprint.empty() && peer.fingerprint == m_dropFingerprint;
            drop.welcome = drop.dropping && m_dropAccepted;
            drop.hint = m_dropHint;
            // No door: the whole pad takes the drops, and a strip along its front edge shows the state.
            BuildEdgeStrip(peer, island.x, island.z, IslandScale().padWidth, IslandScale().padDepth, IslandScale().padHeight, lit, drop, signals,
                TextColorsFor(context.dark), out, context.now);
            const FigureBounds islandPad =
                PadBounds(island.x - IslandScale().padWidth / 2, island.x + IslandScale().padWidth / 2, island.z, IslandScale().padDepth);
            // A port's model that roams keeps to its island, as the workers do.
            const auto chosen = context.peerCpuModels.find(peer.fingerprint);
            ShowDrag showDrag;
            if (!m_showFingerprint.empty() && peer.fingerprint == m_showFingerprint)
            {
                showDrag.over = true;
                showDrag.welcome = m_showAccepted;
                showDrag.hint = m_showHint;
            }
            const auto preview = m_showPreviews.find(peer.fingerprint);
            BuildIsland(peer, island.x, island.z, lit, target, detail, signals, context.dark, context.services, out,
                {lit ? context.Placer() : FigurePlacer{}, context.now, islandPad}, chosen != context.peerCpuModels.end() ? chosen->second : nullptr,
                !context.lowPower, showDrag, preview != m_showPreviews.end() ? preview->second : std::string());
            const float padTop = IslandScale().padHeight;
            BuildWorkers(peer, {island.x + IslandWorkerX, island.z + IslandWorkerZ, IslandWorkerStep, IslandWorkerHeight, padTop, islandPad}, lit,
                context.now, now, context.dark, out, raised, context.Placer(), context.walkers && context.walkers->Roaming());
            BuildBus(context, island, slot, lit, out);
        }
        // This computer's own workers, on its pad, as on the other computers' islands.
        for (const PeerView& peer : m_slots.Peers())
        {
            if (peer.self && !peer.workers.empty())
            {
                const Vec3 center = LocalStationCenter(context.district);
                BuildWorkers(peer, {center.x + LocalWorkerX, center.z + LocalWorkerZ, IslandWorkerStep, IslandWorkerHeight, LocalScale().padHeight,
                           PadBounds(center.x - context.district.padLeft, center.x + context.district.padRight, center.z, LocalScale().padDepth)}, true,
                    context.now, now, context.dark, out, raised, context.Placer(), context.walkers && context.walkers->Roaming());
            }
        }
    }
}
