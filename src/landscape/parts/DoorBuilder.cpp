#include "DoorBuilder.h"

#include "PeerText.h"

#include <algorithm>

namespace Gibson
{
    namespace
    {
        constexpr float FrameWidth = 1.3f;
        constexpr float FrameDepth = 0.5f;
        constexpr float FrameHeight = 0.08f;
        constexpr float PanelWidth = 1.0f;
        constexpr float PanelHeight = 1.0f;
        constexpr float PanelDepth = 0.1f;
        constexpr float LampSize = 0.14f;
        constexpr float BarHeight = 0.06f;
        constexpr float BarDepth = 0.12f;
        constexpr int MaxBadges = 3;
        constexpr float BadgeSize = 0.12f;
        constexpr float BadgeGap = 0.04f;
        constexpr float NameLabelHeight = 0.16f;
        constexpr float NameLabelGap = 0.55f;
        constexpr float StateLabelGap = 0.8f;
        // A door that would take the drop: lit brighter and raised.
        constexpr float DropGlow = 0.35f;
        constexpr float DropLift = 0.12f;
    }

    void BuildDoor(const PeerView& peer, float x, float frontZ, bool lit, const std::string& target, const std::string& detail, const DoorDrop& drop,
        const Palette& palette, const Signals& signals, const TextColors& textColors, LandGeometry& out)
    {
        const float z = frontZ - FrameDepth / 2;
        const Vec3 lamp = peer.state == PeerState::Online ? signals.ok
            : peer.state == PeerState::Looking ? signals.warn
            : peer.paired ? signals.stone
            : signals.trace;
        const bool dropping = drop.dropping;
        const bool welcome = drop.welcome;
        Vec3 panel = lit ? lamp : signals.stone;
        if (welcome)
        {
            panel = Lighten(signals.ok, DropGlow);
        }
        const float frameHeight = welcome ? FrameHeight + DropLift : FrameHeight;
        out.blocks.push_back(Block(x, 0, z, FrameWidth, frameHeight, FrameDepth, welcome ? signals.ok : signals.stone));
        out.blocks.push_back(Block(x, frameHeight, z, PanelWidth, PanelHeight, PanelDepth, panel));
        out.blocks.push_back(Lit(Block(x, frameHeight + PanelHeight, z, LampSize, LampSize, LampSize, lamp), peer.state == PeerState::Online ? 0.9f : 0));
        if (peer.progress >= 0)
        {
            out.blocks.push_back(Block(x, frameHeight, z + FrameDepth / 2, PanelWidth * std::clamp(peer.progress, 0.0f, 1.0f), BarHeight,
                BarDepth, signals.trace));
        }
        else if (peer.gen.running && peer.gen.progress >= 0)
        {
            // The job running there, while no files are moving (they take the bar first).
            out.blocks.push_back(Block(x, frameHeight, z + FrameDepth / 2, PanelWidth * std::clamp(peer.gen.progress, 0.0f, 1.0f), BarHeight,
                BarDepth, signals.ok));
        }
        // One small block per drop waiting behind the one moving.
        for (int i = 0; i < std::min(peer.queued, MaxBadges); ++i)
        {
            out.blocks.push_back(Block(x - PanelWidth / 2 + BadgeSize / 2 + static_cast<float>(i) * (BadgeSize + BadgeGap), frameHeight + PanelHeight + BadgeGap,
                z, BadgeSize, BadgeSize, BadgeSize, signals.trace));
        }
        const Vec3 text = lit ? palette.subtext : textColors.muted;
        out.labels.push_back({ShortLabel(peer.name), x, z + NameLabelGap, NameLabelHeight, text, 1});
        const std::string state = PeerStateText(peer);
        if (dropping && !drop.hint.empty())
        {
            out.labels.push_back({drop.hint, x, z + StateLabelGap, NameLabelHeight, welcome ? textColors.ok : textColors.alert, 1});
        }
        else if (peer.progress >= 0)
        {
            out.labels.push_back({SendingText(peer) + (peer.progressNote.empty() ? std::string() : " · " + ShortLabel(peer.progressNote)), x,
                z + StateLabelGap, NameLabelHeight, signals.trace, 1});
        }
        else if (peer.gen.running)
        {
            out.labels.push_back({GeneratingText(peer) + " · " + ShortLabel(peer.gen.label), x, z + StateLabelGap, NameLabelHeight, signals.ok, 1});
        }
        else if (!state.empty() && !(peer.state == PeerState::Online))
        {
            out.labels.push_back({state, x, z + StateLabelGap, NameLabelHeight, textColors.muted, 1});
        }
        const float top = frameHeight + PanelHeight + LampSize;
        out.boxes.push_back({{x - FrameWidth / 2, 0, z - FrameDepth / 2}, {x + FrameWidth / 2, top, z + FrameDepth / 2},
            {peer.name, detail, {x, top, z}, 0, target}});
    }
}
