#include "ScreenMath.h"

#include <gtest/gtest.h>

namespace Gibson
{
    TEST(ScreenMath, WindowPointsAndRaysAgree)
    {
        const Mat4 viewProj = Perspective(0.8f, 2, 0.1f, 100) * LookAt({0, 5, 10}, {0, 0, 0}, {0, 1, 0});
        // The point looked at is the window's middle.
        const WindowPoint middle = ToWindow(viewProj.Project({0, 0, 0}), 800, 400);
        EXPECT_NEAR(middle.x, 400, 1e-3);
        EXPECT_NEAR(middle.y, 200, 1e-3);
        // And the ray through the middle passes through it.
        const Ray ray = RayThrough(viewProj, 400, 200, 800, 400);
        const Vec3 toTarget = Normalize(Vec3{0, 0, 0} - ray.origin);
        EXPECT_NEAR(Dot(ray.direction, toTarget), 1, 1e-4f);
    }
}
