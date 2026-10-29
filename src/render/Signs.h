#pragma once

#include "GlRenderer.h"
#include "math.h"

#include <vector>

namespace Gibson
{
    // A label standing up in the world (a port number above its pylon).
    struct Sign
    {
        // Bottom middle, where the sign stands.
        Vec3 base;
        // World size up close; signs grow with distance from there.
        float width;
        float height;
        float uv[4];
        float color[4];
    };

    // A rectangle on screen (normalized device coordinates, y up).
    struct ScreenRect
    {
        float x0, y0, x1, y1;
    };

    // How far up each rect must move so it covers none placed before it.
    // Rects are placed in order, so earlier ones keep their spot.
    std::vector<float> Declutter(const std::vector<ScreenRect>& rects, float gap = 0);

    // How much a sign grows at `distance` from the eye: life size up close,
    // up to a few times larger far away, so it stays readable.
    float SignScale(float distance);

    // Quads for one view: each sign faces the camera (`right`, `up`), grows
    // with distance, and the nearest keep their place while signs that would
    // hide behind them on screen are raised above.
    std::vector<QuadInstance> LayoutSigns(const std::vector<Sign>& signs, const Mat4& viewProj, Vec3 eye, Vec3 right, Vec3 up);
}
