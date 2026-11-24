#pragma once

// What the renderer draws, as plain data: the scene and the landscape build
// these without needing a GL context.

#include "Theme.h"
#include "VecMath.h"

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
        // Radians about the vertical axis: it faces (sin yaw, cos yaw).
        float yaw{};
    };

    struct BlockInstance
    {
        float position[3];
        float scale[3];
        float color[3];
        // 0..1: how much it shines by its own light rather than the sun's.
        float emissive{};
    };

    // A soft rounded-rectangle shadow lying on the floor under a block.
    struct ShadowInstance
    {
        float center[2];
        float halfSize[2];
        float radius;
        float opacity;
        float blur;
        // The height of what it lies on: 0 for the floor.
        float y{};
    };

    // Colored light from something lit, lying soft on the floor around it.
    struct GlowInstance
    {
        float center[2];
        float halfSize[2];
        float radius;
        float blur;
        float color[4];
        // The height of what it lies on: 0 for the floor.
        float y{};
    };

    // `billboard` set: the quad turns to face the camera. The axis lengths are
    // the half width and half height; +axisV stays the top edge.
    inline constexpr float BillboardQuad = 1;
    // A billboard painted from the texture's alpha in the instance color.
    // Service marks are black on a clear ground, so the picture itself would
    // vanish on the dark floor.
    inline constexpr float SilhouetteQuad = 2;
    // The same, lying flat in the quad's own axes.
    inline constexpr float FlatSilhouetteQuad = -2;
    // How far a floor billboard's base sits above the ground.
    inline constexpr float BillboardLift = 0.012f;

    // A textured quad: center ± axisU spans the texture's width, center ± axisV
    // its height (+axisV is the top edge). A billboard ignores the axis
    // directions and uses their lengths as half extents.
    struct QuadInstance
    {
        float center[3];
        float axisU[3];
        float axisV[3];
        float uv[4];
        float color[4];
        float billboard{};
    };

    // Right and up for a quad at `center` facing `eye`. World up keeps the
    // text from rolling. The quad shader uses the same basis.
    struct BillboardFrame
    {
        Vec3 right;
        Vec3 up;
    };

    inline BillboardFrame FrameFacing(Vec3 center, Vec3 eye)
    {
        constexpr float Degenerate = 1e-4f;
        const Vec3 toEye = eye - center;
        const float len = Length(toEye);
        const Vec3 forward = len > Degenerate ? toEye * (1.0f / len) : Vec3{0, 0, 1};
        Vec3 right = Cross({0, 1, 0}, forward);
        const float rightLen = Length(right);
        right = rightLen < Degenerate ? Vec3{1, 0, 0} : right * (1.0f / rightLen);
        return {right, Cross(forward, right)};
    }

    // Distance along the ray to that camera-facing quad, or negative on a miss.
    inline float IntersectBillboard(const Ray& ray, Vec3 center, float halfU, float halfV)
    {
        constexpr float Parallel = 1e-6f;
        const BillboardFrame frame = FrameFacing(center, ray.origin);
        const Vec3 normal = Cross(frame.right, frame.up);
        const float denom = Dot(ray.direction, normal);
        if (std::fabs(denom) < Parallel)
        {
            return -1;
        }
        const float t = Dot(center - ray.origin, normal) / denom;
        if (t < 0)
        {
            return -1;
        }
        const Vec3 delta = ray.origin + ray.direction * t - center;
        if (std::fabs(Dot(delta, frame.right)) > halfU || std::fabs(Dot(delta, frame.up)) > halfV)
        {
            return -1;
        }
        return t;
    }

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
        // A steady surface under things (a river bed, the ground under a row of
        // buildings): it covers the floor rather than lighting it.
        Mat,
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
        // What the camera is looking at; the floor is lit around it.
        Vec3 focus;
    };
}
