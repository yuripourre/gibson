#include "math.h"

#include "ScreenMath.h"

#include <gtest/gtest.h>

namespace Gibson
{
    namespace
    {
        void ExpectNear(Vec3 actual, Vec3 expected, float tolerance = 1e-4f)
        {
            EXPECT_NEAR(actual.x, expected.x, tolerance);
            EXPECT_NEAR(actual.y, expected.y, tolerance);
            EXPECT_NEAR(actual.z, expected.z, tolerance);
        }
    }

    TEST(Math, VectorBasics)
    {
        EXPECT_FLOAT_EQ(Dot({1, 2, 3}, {4, 5, 6}), 32);
        ExpectNear(Cross({1, 0, 0}, {0, 1, 0}), {0, 0, 1});
        EXPECT_FLOAT_EQ(Length({3, 4, 0}), 5);
        ExpectNear(Normalize({0, 0, 7}), {0, 0, 1});
        ExpectNear(Lerp({0, 0, 0}, {2, 4, 6}, 0.5f), {1, 2, 3});
    }

    TEST(Math, InverseUndoesAMatrix)
    {
        const Mat4 m = Perspective(0.8f, 1.5f, 0.1f, 100) * LookAt({3, 4, 5}, {0, 0, 0}, {0, 1, 0});
        const Mat4 product = Inverse(m) * m;
        const Mat4 identity = Mat4::Identity();
        for (int i = 0; i < 16; ++i)
        {
            EXPECT_NEAR(product.m[i], identity.m[i], 1e-4f) << "element " << i;
        }
    }

    TEST(Math, InverseOfASingularMatrixIsZero)
    {
        const Mat4 zero;
        for (float v : Inverse(zero).m)
        {
            EXPECT_EQ(v, 0);
        }
    }

    TEST(Math, ProjectsWhatTheCameraLooksAtToTheCenter)
    {
        const Mat4 viewProj = Perspective(0.8f, 1.5f, 0.1f, 100) * LookAt({0, 5, 10}, {1, 0, -2}, {0, 1, 0});
        const Vec3 ndc = viewProj.Project({1, 0, -2});
        EXPECT_NEAR(ndc.x, 0, 1e-5f);
        EXPECT_NEAR(ndc.y, 0, 1e-5f);
        EXPECT_GT(ndc.z, -1);
        EXPECT_LT(ndc.z, 1);
    }

    TEST(Math, LookAtRowsAreTheCameraAxes)
    {
        const Mat4 view = LookAt({0, 0, 5}, {0, 0, 0}, {0, 1, 0});
        // Looking down -z: right is +x and up is +y.
        ExpectNear({view.m[0], view.m[4], view.m[8]}, {1, 0, 0});
        ExpectNear({view.m[1], view.m[5], view.m[9]}, {0, 1, 0});
    }

    TEST(Math, IntersectBoxHitsAtTheNearFace)
    {
        const Ray ray{{0, 0.5f, 10}, {0, 0, -1}};
        EXPECT_NEAR(IntersectBox(ray, {-1, 0, -1}, {1, 1, 1}), 9, 1e-5f);
    }

    TEST(Math, IntersectBoxMisses)
    {
        EXPECT_LT(IntersectBox({{5, 0.5f, 10}, {0, 0, -1}}, {-1, 0, -1}, {1, 1, 1}), 0);
        // Pointing away from the box.
        EXPECT_LT(IntersectBox({{0, 0.5f, 10}, {0, 0, 1}}, {-1, 0, -1}, {1, 1, 1}), 0);
        // Parallel to a face, outside the slab.
        EXPECT_LT(IntersectBox({{0, 2, 10}, {0, 0, -1}}, {-1, 0, -1}, {1, 1, 1}), 0);
    }

    TEST(Math, IntersectBoxFromInsideIsZero)
    {
        EXPECT_EQ(IntersectBox({{0, 0.5f, 0}, {0, 0, -1}}, {-1, 0, -1}, {1, 1, 1}), 0);
    }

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
