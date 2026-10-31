#include "PeersPart.h"

#include "Format.h"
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
        constexpr float GaugeX = 0.32f;
        constexpr float GaugeWidth = 0.14f;
        constexpr float GaugeHeight = 0.9f;
        constexpr float GaugeBehind = 0.55f;
        constexpr float BarHeight = 0.06f;
        constexpr float BarDepth = 0.12f;
        constexpr float NameLabelHeight = 0.16f;
        constexpr float NameLabelGap = 0.55f;
        constexpr float StateLabelGap = 0.8f;
        constexpr float PercentScale = 100.0f;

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

        std::string Ago(double seconds)
        {
            return FormatDuration(std::max(0.0, seconds)) + " ago";
        }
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
            text += "\n" + (peer.progressNote.empty() ? std::string("Sending") : peer.progressNote) + " " +
                std::to_string(static_cast<int>(peer.progress * PercentScale)) + "%";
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

    void PeersPart::Build(LandContext& context, LandGeometry& out) const
    {
        const Palette& palette = PaletteFor(context.dark);
        const Signals& signals = SignalsFor(context.dark);
        const District& district = context.district;
        const float z = district.oz - DoorZ;
        const double now = static_cast<double>(g_get_real_time()) / G_USEC_PER_SEC;
        for (size_t slot = 0; slot < m_slots.size(); ++slot)
        {
            const auto found = std::find_if(m_peers.begin(), m_peers.end(), [&](const PeerView& p) { return p.fingerprint == m_slots[slot]; });
            if (m_slots[slot].empty() || found == m_peers.end())
            {
                continue;
            }
            const PeerView& peer = *found;
            const float x = district.ox - FirstDoor - static_cast<float>(slot) * DoorStep;
            const bool lit = Reachable(peer);
            const Vec3 lamp = peer.self ? signals.ok : peer.state == PeerState::Online ? signals.ok
                : peer.state == PeerState::Looking ? signals.warn
                : peer.paired ? signals.stone
                : signals.trace;
            const Vec3 panel = lit ? lamp : signals.stone;
            out.blocks.push_back(Block(x, 0, z, FrameWidth, FrameHeight, FrameDepth, signals.stone));
            out.blocks.push_back(Block(x, FrameHeight, z, PanelWidth, PanelHeight, PanelDepth, panel));
            out.blocks.push_back(Block(x, FrameHeight + PanelHeight, z, LampSize, LampSize, LampSize, lamp));
            if (lit && peer.stats.known)
            {
                const float cpu = static_cast<float>(peer.stats.cpuPercent) / PercentScale;
                const float memory = Fraction(peer.stats.memUsed, peer.stats.memTotal);
                const float disk = FullestDisk(peer.stats);
                const float gz = z - GaugeBehind;
                out.blocks.push_back(Block(x - GaugeX, 0, gz, GaugeWidth, GaugeHeight * cpu, GaugeWidth, LoadColor(signals, cpu)));
                out.blocks.push_back(Block(x, 0, gz, GaugeWidth, GaugeHeight * memory, GaugeWidth, Pressure(signals.ok, signals, memory)));
                out.blocks.push_back(Block(x + GaugeX, 0, gz, GaugeWidth, GaugeHeight * disk, GaugeWidth, Pressure(signals.ok, signals, disk)));
            }
            if (peer.progress >= 0)
            {
                out.blocks.push_back(Block(x, FrameHeight, z + FrameDepth / 2, PanelWidth * std::clamp(peer.progress, 0.0f, 1.0f), BarHeight,
                    BarDepth, signals.trace));
            }
            const Vec3 text = lit ? palette.subtext : signals.stone;
            out.labels.push_back({ShortLabel(peer.name), x, z + NameLabelGap, NameLabelHeight, text, 1});
            const std::string state = peer.self ? std::string() : PeerStateText(peer);
            if (!state.empty() && !(peer.state == PeerState::Online))
            {
                out.labels.push_back({state, x, z + StateLabelGap, NameLabelHeight, signals.stone, 1});
            }
            const float top = FrameHeight + PanelHeight + LampSize;
            out.boxes.push_back({{x - FrameWidth / 2, 0, z - FrameDepth / 2}, {x + FrameWidth / 2, top, z + FrameDepth / 2},
                {peer.name, PeerDetail(peer, now), {x, top, z}, 0, lit || !peer.paired ? ShareScheme + peer.fingerprint : std::string()}});
        }
    }
}
