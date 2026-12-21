#include "DoorBuilder.h"

#include "PeerText.h"

#include <algorithm>

namespace Gibson
{
    namespace
    {
        // The strip keeps clear of the corners, where the frame of a drop runs.
        constexpr float StripMargin = 0.45f;
        constexpr float StripHeight = 0.05f;
        constexpr float StripDepth = 0.1f;
        constexpr float BarHeight = 0.05f;
        constexpr float BarDepth = 0.1f;
        constexpr int MaxBadges = 3;
        constexpr float BadgeSize = 0.12f;
        constexpr float BadgeGap = 0.04f;
        constexpr float StateLabelHeight = 0.16f;
        // The state lies on the floor this far in front of the edge.
        constexpr float StateLabelGap = 0.35f;
        // The frame that lights around a pad that is dragged over.
        constexpr float FrameThickness = 0.12f;
        constexpr float FrameHeight = 0.05f;
        constexpr float FrameGlow = 0.8f;
    }

    void BuildEdgeStrip(const PeerView& peer, float x, float z, float padWidth, float padDepth, float padHeight, bool lit, const DoorDrop& drop,
        const Signals& signals, const TextColors& textColors, LandGeometry& out, float now)
    {
        const float front = z + padDepth / 2;
        const float stripZ = front - StripDepth / 2;
        const float stripWidth = padWidth - 2 * StripMargin;
        const Vec3 lamp = peer.state == PeerState::Online ? signals.ok
            : peer.state == PeerState::Looking ? signals.warn
            : peer.paired ? signals.stone
            : signals.trace;
        // The strip is the pad's lamp: its color is the computer's state, and it glows while online.
        out.blocks.push_back(Lit(Block(x, padHeight, stripZ, stripWidth, StripHeight, StripDepth, lit ? lamp : signals.stone), lit && peer.state == PeerState::Online ? 0.6f : 0));
        const float barY = padHeight + StripHeight;
        if (PeerUpdating(peer))
        {
            // No percentage is known: a full bar in the warning color says it is under way.
            out.blocks.push_back(Lit(Block(x, barY, stripZ, stripWidth, BarHeight, BarDepth, Lerp(signals.stone, signals.warn, 0.4f + 0.6f * UpdatePulse(now))), UpdatePulse(now)));
        }
        else if (peer.progress >= 0)
        {
            out.blocks.push_back(Block(x, barY, stripZ, stripWidth * std::clamp(peer.progress, 0.0f, 1.0f), BarHeight, BarDepth, signals.trace));
        }
        else if (peer.gen.running && GeneratingProgress(peer) >= 0)
        {
            // The jobs running there (together), while no files are moving (they take the bar first).
            out.blocks.push_back(Block(x, barY, stripZ, stripWidth * std::clamp(GeneratingProgress(peer), 0.0f, 1.0f), BarHeight, BarDepth, signals.ok));
        }
        // One small block per drop waiting behind the one moving.
        for (int i = 0; i < std::min(peer.queued, MaxBadges); ++i)
        {
            out.blocks.push_back(Block(x - stripWidth / 2 + BadgeSize / 2 + static_cast<float>(i) * (BadgeSize + BadgeGap), barY + BarHeight + BadgeGap, stripZ,
                BadgeSize, BadgeSize, BadgeSize, signals.trace));
        }
        // Files over the pad: a frame around its edge says it would take them (or not).
        if (drop.dropping)
        {
            const Vec3 color = drop.welcome ? signals.ok : signals.hot;
            const float y = padHeight;
            const float halfW = padWidth / 2 - FrameThickness / 2, halfD = padDepth / 2 - FrameThickness / 2;
            out.blocks.push_back(Lit(Block(x, y, z - halfD, padWidth, FrameHeight, FrameThickness, color), FrameGlow));
            out.blocks.push_back(Lit(Block(x, y, z + halfD, padWidth, FrameHeight, FrameThickness, color), FrameGlow));
            out.blocks.push_back(Lit(Block(x - halfW, y, z, FrameThickness, FrameHeight, padDepth - 2 * FrameThickness, color), FrameGlow));
            out.blocks.push_back(Lit(Block(x + halfW, y, z, FrameThickness, FrameHeight, padDepth - 2 * FrameThickness, color), FrameGlow));
        }
        const std::string state = PeerStateText(peer);
        const float labelZ = front + StateLabelGap;
        if (drop.dropping && !drop.hint.empty())
        {
            out.labels.push_back({drop.hint, x, labelZ, StateLabelHeight, drop.welcome ? textColors.ok : textColors.alert, 1});
        }
        else if (PeerUpdating(peer))
        {
            out.labels.push_back({peer.updateSending ? "Sending Gibson…" : "Updating Gibson…", x, labelZ, StateLabelHeight, signals.warn, 1});
        }
        else if (peer.progress >= 0)
        {
            out.labels.push_back({SendingText(peer) + (peer.progressNote.empty() ? std::string() : " · " + ShortLabel(peer.progressNote)), x, labelZ, StateLabelHeight,
                signals.trace, 1});
        }
        else if (peer.gen.running)
        {
            // A lone job's label; several are counted.
            const std::string what = peer.otherGen.empty() ? " · " + ShortLabel(peer.gen.label) : std::string();
            out.labels.push_back({GeneratingText(peer) + what, x, labelZ, StateLabelHeight, signals.ok, 1});
        }
        else if (!state.empty() && !(peer.state == PeerState::Online))
        {
            out.labels.push_back({state, x, labelZ, StateLabelHeight, textColors.muted, 1});
        }
    }
}
