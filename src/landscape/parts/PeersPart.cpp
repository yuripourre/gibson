#include "PeersPart.h"

#include "Format.h"
#include "Station.h"
#include "Theme.h"

#include <glib.h>

#include <algorithm>

namespace Gibson
{
    namespace
    {
        constexpr float FirstDoor = 5.0f;
        constexpr float DoorStep = 2.0f;
        constexpr float DoorZ = 6.0f;
        constexpr float FrameWidth = 1.3f;
        constexpr float FrameDepth = 0.5f;
        constexpr float FrameHeight = 0.08f;
        constexpr float PanelWidth = 1.0f;
        constexpr float PanelHeight = 1.0f;
        constexpr float PanelDepth = 0.1f;
        constexpr float LampSize = 0.14f;
        // An island per other computer, in a row behind the wall.
        constexpr float IslandStep = 6.0f;
        constexpr float IslandGap = 9.0f;
        constexpr float DefaultRiverBack = 30.0f;
        constexpr float WallBehind = 4.0f;
        constexpr float PadWidth = 5.0f;
        constexpr float PadDepth = 4.4f;
        constexpr float PadHeight = 0.1f;
        constexpr float PadLighten = 0.06f;
        constexpr float PieceScale = 0.8f;
        constexpr float PieceZ = -0.5f;
        constexpr float MemoryX = -1.7f;
        constexpr float DiskX = 1.3f;
        constexpr float DiskStep = 0.6f;
        constexpr size_t MaxIslandDisks = 3;
        constexpr float BlockWidth = 0.5f;
        constexpr float BlockHeight = 1.4f;
        constexpr float BlockDepth = 0.3f;
        constexpr float BlockInset = 0.12f;
        constexpr float MemoryPressureFloor = 0.15f;
        constexpr float MemoryPressureSpan = 0.85f;
        constexpr float BarHeight = 0.06f;
        constexpr float BarDepth = 0.12f;
        constexpr int MaxBadges = 3;
        constexpr float BadgeSize = 0.12f;
        constexpr float BadgeGap = 0.04f;
        constexpr float NameLabelHeight = 0.16f;
        constexpr float NameLabelGap = 0.55f;
        constexpr float StateLabelGap = 0.8f;
        constexpr float PercentScale = 100.0f;
        // A door that would take the drop: lit brighter and raised.
        constexpr float DropGlow = 0.35f;
        constexpr float DropLift = 0.12f;

        float Fraction(double used, double total)
        {
            return total > 0 ? static_cast<float>(std::clamp(used / total, 0.0, 1.0)) : 0.0f;
        }

        float FullestDisk(const PeerStats& stats)
        {
            float fullest = 0;
            for (const PeerDisk& disk : stats.disks)
            {
                fullest = std::max(fullest, Fraction(disk.used, disk.total));
            }
            return fullest;
        }

        // The computer itself, standing on a pad: its CPU prism, memory block
        // and disk blocks like the ones of this machine, in stone while it
        // is off or has told nothing. All of it answers to the door's address.
        void BuildIsland(const PeerView& peer, float x, float z, bool lit, const std::string& target, const std::string& detail, const Signals& signals,
            LandGeometry& out)
        {
            const bool known = lit && peer.stats.known;
            const float cpu = known ? static_cast<float>(peer.stats.cpuPercent) / PercentScale : 0.0f;
            const float memory = known ? Fraction(peer.stats.memUsed, peer.stats.memTotal) : 0.0f;
            const Vec3 padColor = lit ? Lighten(signals.stone, PadLighten) : signals.stone;
            out.blocks.push_back(Block(x, 0, z, PadWidth, PadHeight, PadDepth, padColor));
            out.boxes.push_back({{x - PadWidth / 2, 0, z - PadDepth / 2}, {x + PadWidth / 2, PadHeight, z + PadDepth / 2}, {peer.name, detail, {x, PadHeight, z}, 0, target}});
            const float pz = z + PieceZ;

            const float top = BuildPyramid(x, PadHeight, pz, PieceScale, known ? LoadColor(signals, cpu) : signals.stone, out);
            const float half = PyramidBaseWidth * PieceScale / 2;
            const std::string cpuText = known ? "CPU " + std::to_string(peer.stats.cpuPercent) + "%" +
                    (peer.stats.cores > 0 ? " of " + std::to_string(peer.stats.cores) + " cores" : std::string())
                                              : std::string("CPU");
            out.boxes.push_back({{x - half, PadHeight, pz - half}, {x + half, top, pz + half}, {peer.name + " · CPU", cpuText, {x, top, pz}, 0, target}});

            const float mx = x + MemoryX;
            BuildTank({mx, PadHeight, pz}, BlockWidth, BlockHeight, BlockDepth, BlockInset, memory, signals.stone,
                known ? Pressure(signals.trace, signals, (memory - MemoryPressureFloor) / MemoryPressureSpan) : signals.stone, out);
            out.boxes.push_back({{mx - BlockWidth / 2, PadHeight, pz - BlockDepth / 2}, {mx + BlockWidth / 2, PadHeight + BlockHeight, pz + BlockDepth / 2},
                {peer.name + " · Memory", known ? FormatSize(peer.stats.memUsed) + " of " + FormatSize(peer.stats.memTotal) : std::string("Memory"),
                    {mx, PadHeight + BlockHeight, pz}, 0, target}});

            std::vector<PeerDisk> disks;
            if (known)
            {
                disks = peer.stats.disks;
                std::stable_sort(disks.begin(), disks.end(), [](const PeerDisk& a, const PeerDisk& b) {
                    return Fraction(a.used, a.total) > Fraction(b.used, b.total);
                });
                disks.resize(std::min(disks.size(), MaxIslandDisks));
            }
            for (size_t i = 0; i < disks.size(); ++i)
            {
                const float dx = x + DiskX + static_cast<float>(i) * DiskStep;
                const float fill = Fraction(disks[i].used, disks[i].total);
                BuildTank({dx, PadHeight, pz}, BlockWidth, BlockHeight, BlockDepth, BlockInset, fill, signals.stone, DiskColor(signals, fill, 0.0f), out);
                out.boxes.push_back({{dx - BlockWidth / 2, PadHeight, pz - BlockDepth / 2}, {dx + BlockWidth / 2, PadHeight + BlockHeight, pz + BlockDepth / 2},
                    {peer.name + " · " + disks[i].name, FormatSize(disks[i].used) + " of " + FormatSize(disks[i].total), {dx, PadHeight + BlockHeight, pz}, 0,
                        target}});
            }
        }

        std::string Ago(double seconds)
        {
            return FormatDuration(std::max(0.0, seconds)) + " ago";
        }
    }

    std::string SendingText(const PeerView& peer)
    {
        if (peer.filesTotal <= 0)
        {
            return "Sending";
        }
        const int now = std::min(peer.filesDone + 1, peer.filesTotal);
        return "Sending " + std::to_string(now) + " of " + std::to_string(peer.filesTotal);
    }

    std::string PeerStateText(const PeerView& peer)
    {
        if (peer.self)
        {
            return "This computer";
        }
        switch (peer.state)
        {
        case PeerState::Unpaired:
            return "Not paired";
        case PeerState::Looking:
            return "Connecting";
        case PeerState::Online:
            return "Online";
        case PeerState::Asleep:
            return "Asleep";
        case PeerState::Off:
            return "(turned off)";
        case PeerState::Unreachable:
            return "(not reachable)";
        case PeerState::Firewalled:
            return "(blocked by a firewall)";
        }
        return {};
    }

    std::string PeerDetail(const PeerView& peer, double now)
    {
        std::string text = PeerStateText(peer);
        if (!peer.self && !Reachable(peer) && peer.lastSeen > 0)
        {
            text += " · last seen " + Ago(now - peer.lastSeen);
        }
        if (!peer.paired && !peer.self)
        {
            return text + "\nDouble-click to pair and browse its shared folder";
        }
        if (Reachable(peer) && peer.stats.known)
        {
            const PeerStats& stats = peer.stats;
            text += "\nCPU " + std::to_string(stats.cpuPercent) + "%";
            if (stats.cores > 0)
            {
                text += " of " + std::to_string(stats.cores) + " cores";
            }
            text += "\nMemory " + FormatSize(stats.memUsed) + " of " + FormatSize(stats.memTotal);
            for (const PeerDisk& disk : stats.disks)
            {
                text += "\n" + disk.name + " " + FormatSize(disk.used) + " of " + FormatSize(disk.total);
            }
        }
        if (Reachable(peer))
        {
            text += "\nDouble-click to browse, drop files here to send them";
        }
        if (peer.progress >= 0)
        {
            text += "\n" + SendingText(peer) + " · " + std::to_string(static_cast<int>(peer.progress * PercentScale)) + "%";
            if (!peer.progressNote.empty())
            {
                text += "\n" + peer.progressNote;
            }
            if (peer.queued > 0)
            {
                text += "\nWaiting:";
                for (const std::string& name : peer.waiting)
                {
                    text += " " + name + ";";
                }
                const int more = peer.queued - static_cast<int>(peer.waiting.size());
                text += more > 0 ? " and " + std::to_string(more) + " more drops" : std::string();
            }
        }
        return text;
    }

    std::vector<std::string> PeersPart::Order(const std::vector<PeerView>& peers)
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

    void PeersPart::Set(std::vector<PeerView> peers)
    {
        m_peers = std::move(peers);
        AssignSlots(m_slots, Order(m_peers), MaxDoors);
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
        const District& district = context.district;
        const double now = static_cast<double>(g_get_real_time()) / G_USEC_PER_SEC;
        for (size_t slot = 0; slot < m_slots.size(); ++slot)
        {
            const auto found = std::find_if(m_peers.begin(), m_peers.end(), [&](const PeerView& p) { return p.fingerprint == m_slots[slot]; });
            if (m_slots[slot].empty() || found == m_peers.end())
            {
                continue;
            }
            const PeerView& peer = *found;
            const bool lit = Reachable(peer);
            // This computer keeps a door on the near bank; the others stand
            // on islands behind the wall, each with its door at the front edge.
            const float back = (context.riverBack != 0 ? context.riverBack : district.oz - DefaultRiverBack) - WallBehind - IslandGap;
            const float islandX = district.ox + (static_cast<float>(slot) - 1.0f - static_cast<float>(MaxDoors - 2) / 2.0f) * IslandStep;
            const float islandZ = back - PadDepth / 2;
            const float x = peer.self ? district.ox - FirstDoor - static_cast<float>(slot) * DoorStep : islandX;
            const float z = peer.self ? district.oz - DoorZ : islandZ + PadDepth / 2 - FrameDepth / 2;
            const std::string target = lit || !peer.paired ? ShareScheme + peer.fingerprint : std::string();
            const Vec3 lamp = peer.self ? signals.ok : peer.state == PeerState::Online ? signals.ok
                : peer.state == PeerState::Looking ? signals.warn
                : peer.paired ? signals.stone
                : signals.trace;
            const bool dropping = !m_dropFingerprint.empty() && peer.fingerprint == m_dropFingerprint;
            const bool welcome = dropping && m_dropAccepted;
            Vec3 panel = lit ? lamp : signals.stone;
            if (welcome)
            {
                panel = Lighten(signals.ok, DropGlow);
            }
            const float frameHeight = welcome ? FrameHeight + DropLift : FrameHeight;
            out.blocks.push_back(Block(x, 0, z, FrameWidth, frameHeight, FrameDepth, welcome ? signals.ok : signals.stone));
            out.blocks.push_back(Block(x, frameHeight, z, PanelWidth, PanelHeight, PanelDepth, panel));
            out.blocks.push_back(Block(x, frameHeight + PanelHeight, z, LampSize, LampSize, LampSize, lamp));
            const std::string detail = PeerDetail(peer, now);
            if (peer.progress >= 0)
            {
                out.blocks.push_back(Block(x, frameHeight, z + FrameDepth / 2, PanelWidth * std::clamp(peer.progress, 0.0f, 1.0f), BarHeight,
                    BarDepth, signals.trace));
            }
            // One small block per drop waiting behind the one moving.
            for (int i = 0; i < std::min(peer.queued, MaxBadges); ++i)
            {
                out.blocks.push_back(Block(x - PanelWidth / 2 + BadgeSize / 2 + static_cast<float>(i) * (BadgeSize + BadgeGap), frameHeight + PanelHeight + BadgeGap,
                    z, BadgeSize, BadgeSize, BadgeSize, signals.trace));
            }
            const Vec3 text = lit ? palette.subtext : signals.stone;
            out.labels.push_back({ShortLabel(peer.name), x, z + NameLabelGap, NameLabelHeight, text, 1});
            const std::string state = peer.self ? std::string() : PeerStateText(peer);
            if (dropping && !m_dropHint.empty())
            {
                out.labels.push_back({m_dropHint, x, z + StateLabelGap, NameLabelHeight, welcome ? signals.ok : signals.alert, 1});
            }
            else if (peer.progress >= 0)
            {
                out.labels.push_back({SendingText(peer) + (peer.progressNote.empty() ? std::string() : " · " + ShortLabel(peer.progressNote)), x,
                    z + StateLabelGap, NameLabelHeight, signals.trace, 1});
            }
            else if (!state.empty() && !(peer.state == PeerState::Online))
            {
                out.labels.push_back({state, x, z + StateLabelGap, NameLabelHeight, signals.stone, 1});
            }
            const float top = frameHeight + PanelHeight + LampSize;
            out.boxes.push_back({{x - FrameWidth / 2, 0, z - FrameDepth / 2}, {x + FrameWidth / 2, top, z + FrameDepth / 2},
                {peer.name, detail, {x, top, z}, 0, target}});
            if (!peer.self)
            {
                BuildIsland(peer, islandX, islandZ, lit, target, detail, signals, out);
            }
        }
    }
}
