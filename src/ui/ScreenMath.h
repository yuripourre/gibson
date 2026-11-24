#pragma once

#include "VecMath.h"

namespace Gibson
{
    struct WindowPoint
    {
        double x, y;
    };

    // Normalized device coordinates to window pixels (y down), and back.
    inline WindowPoint ToWindow(Vec3 ndc, int width, int height)
    {
        return {(ndc.x * 0.5 + 0.5) * width, (0.5 - ndc.y * 0.5) * height};
    }

    // The ray from the eye through window point (x, y), given the view-projection.
    inline Ray RayThrough(const Mat4& viewProj, double x, double y, int width, int height)
    {
        const float nx = static_cast<float>(2 * x / (width < 1 ? 1 : width) - 1);
        const float ny = static_cast<float>(1 - 2 * y / (height < 1 ? 1 : height));
        const Mat4 inverse = Inverse(viewProj);
        const Vec3 nearPoint = inverse.Project({nx, ny, -1});
        const Vec3 farPoint = inverse.Project({nx, ny, 1});
        return {nearPoint, Normalize(farPoint - nearPoint)};
    }
}
