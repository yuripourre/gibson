#include "DoorBuilder.h"

#include "PeerText.h"

#include <algorithm>

namespace Gibson
{
    namespace
    {
        constexpr float StateLabelHeight = 0.16f;
        // The state lies on the floor this far in front of the edge.
        constexpr float StateLabelGap = 0.35f;
        // The frame that lights around a pad that is dragged over.
        constexpr float FrameThickness = 0.12f;
        constexpr float FrameHeight = 0.05f;
        constexpr float FrameGlow = 0.8f;
        // The padlock of a locked island: body width, its distance from the pad's corner, its glow.
        constexpr float LockBody = 0.5f;
        constexpr float LockInset = 0.55f;
        constexpr float LockGlow = 0.6f;
    }

    void BuildEdgeStrip(const PeerView& peer, float x, float z, float padWidth, float padDepth, float padHeight, bool /*lit*/, const DoorDrop& drop,
        const Signals& signals, const TextColors& textColors, LandGeometry& out, float /*now*/)
    {
        const float front = z + padDepth / 2;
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
        // A locked island wears a padlock on its front corner: its pad cannot be dragged.
        if (peer.locked)
        {
            const float lockX = x + padWidth / 2 - LockInset;
            const float lockZ = front - LockInset;
            const Vec3 color = signals.warn;
            out.blocks.push_back(Lit(Block(lockX, padHeight, lockZ, LockBody, LockBody * 0.8f, LockBody * 0.7f, color), LockGlow));
            const float shackleY = padHeight + LockBody * 0.8f;
            const float arm = LockBody * 0.18f;
            out.blocks.push_back(Lit(Block(lockX - LockBody * 0.32f, shackleY, lockZ, arm, LockBody * 0.5f, arm, color), LockGlow));
            out.blocks.push_back(Lit(Block(lockX + LockBody * 0.32f, shackleY, lockZ, arm, LockBody * 0.5f, arm, color), LockGlow));
            out.blocks.push_back(Lit(Block(lockX, shackleY + LockBody * 0.5f - arm, lockZ, LockBody * 0.82f, arm, arm, color), LockGlow));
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
