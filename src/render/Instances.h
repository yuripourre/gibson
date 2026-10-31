#pragma once

// What the renderer draws, as plain data: the scene and the landscape build
// these without needing a GL context.

#include "Theme.h"
#include "math.h"

namespace Gibson
{
    // Toward the sun: front-left and high, so blocks face the light and their
    // shadows fall behind them rather than over the names in front.
    inline Vec3 SunDirection()
    {
        return Normalize({-0.4f, 1.0f, 0.35f});
    }

    // One custom 3D mesh instance (same lighting as blocks).
    struct ModelInstance
    {
        float position[3];
        float scale;
        float tint[3];
        float glow;
    };

    struct BlockInstance
    {
        float position[3];
        float scale[3];
        float color[3];
    };

    // A soft rounded-rectangle shadow lying on the floor under a block.
    struct ShadowInstance
    {
        float center[2];
        float halfSize[2];
        float radius;
        float opacity;
        float blur;
    };

    // A textured quad: center ± axisU spans the texture's width, center ± axisV
    // its height (+axisV is the top edge).
    struct QuadInstance
    {
        float center[3];
        float axisU[3];
        float axisV[3];
        float uv[4];
        float color[4];
    };

    // A strip lying on the floor from `segment` (x0, z0) to (x1, z1).
    enum class FlowKind
    {
        // Ripples drifting along at `speed` units/s.
        Water,
        // A steady line.
        Trace,
        // A bright blob running the length once, from time `phase` for `speed` seconds.
        Pulse,
        // A dashed line.
        Dashes,
    };

    struct FlowInstance
    {
        float segment[4];
        // width, kind, speed (or duration), phase
        float params[4];
        float color[4];
    };

    struct FrameParams
    {
        Mat4 viewProj;
        Vec3 eye;
        const Palette* palette;
        float fogStart;
        float fogEnd;
        // The sky: the horizon color is also what the scene fades into.
        Vec3 fogColor;
        Vec3 skyTop;
        // Seconds, for flowing water and pulses.
        float time;
    };
}
