#pragma once

#include "LandParts.h"
#include "Theme.h"

namespace Gibson
{
    // The shapes of a computer, shared by this machine's district and the
    // islands of the others, so both look alike.

    // The CPU's stepped pyramid: its base is `PyramidBaseWidth` wide and it
    // rises `PyramidTiers * PyramidTierHeight`, both times `scale`.
    constexpr int PyramidTiers = 4;
    constexpr float PyramidBaseWidth = 1.15f;
    constexpr float PyramidTierHeight = 0.42f;

    // Stands the pyramid on `baseY` at (x, z), each tier a little lighter than
    // the one below so the steps read. Returns the height of its top.
    float BuildPyramid(float x, float baseY, float z, float scale, Vec3 glow, LandGeometry& out, float emissive = 0);

    // A frame with a fill in front of it, like a wall section: `fill` (0..1)
    // of the height, `inset` narrower than the frame.
    void BuildTank(Vec3 at, float width, float height, float depth, float inset, float fill, Vec3 frame, Vec3 color, LandGeometry& out);

    // A disk's fill: the trace color, warming past 70% full, lit by `io`.
    Vec3 DiskColor(const Signals& signals, float fill, float io);
}
