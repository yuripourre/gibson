#include "Signs.h"

#include <gtest/gtest.h>

namespace Gibson
{
    namespace
    {
        Sign SignAt(Vec3 base)
        {
            return {base, 1.0f, 0.3f, {0, 0, 1, 1}, {1, 1, 1, 1}};
        }

        struct View
        {
            Mat4 viewProj;
            Vec3 eye, right, up;
        };

        // Looking at the origin from in front (+z) and a little above.
        View FrontView(float distance = 6)
        {
            const Vec3 eye{0, 2, distance};
            const Mat4 view = LookAt(eye, {0, 0, 0}, {0, 1, 0});
            return {Perspective(0.8f, 16.0f / 9, 0.1f, 200) * view, eye, {view.m[0], view.m[4], view.m[8]}, {view.m[1], view.m[5], view.m[9]}};
        }

        float CenterY(const QuadInstance& quad) { return quad.center[1]; }
    }

    TEST(Declutter, LeavesSeparateRectsAlone)
    {
        const auto shifts = Declutter({{0, 0, 1, 1}, {2, 0, 3, 1}, {0, 2, 1, 3}});
        EXPECT_EQ(shifts, (std::vector<float>{0, 0, 0}));
    }

    TEST(Declutter, RaisesALaterRectAboveAnEarlierOne)
    {
        const auto shifts = Declutter({{0, 0, 2, 1}, {1, 0.5f, 3, 1.5f}}, 0.1f);
        EXPECT_FLOAT_EQ(shifts[0], 0);
        EXPECT_FLOAT_EQ(shifts[1], 0.6f);
    }

    TEST(Declutter, StacksRectsInOrder)
    {
        const auto shifts = Declutter({{0, 0, 1, 1}, {0, 0, 1, 1}, {0, 0, 1, 1}});
        EXPECT_EQ(shifts, (std::vector<float>{0, 1, 2}));
    }

    TEST(Declutter, KeepsClimbingPastWhatItMovesInto)
    {
        // The third rect is pushed off the first, into the second, and then past it.
        const auto shifts = Declutter({{0, 0, 1, 1}, {0, 1.2f, 1, 2.2f}, {0, 0.5f, 1, 1.5f}});
        EXPECT_FLOAT_EQ(shifts[2], 1.7f);
    }

    TEST(Declutter, TouchingIsNotOverlapping)
    {
        EXPECT_EQ(Declutter({{0, 0, 1, 1}, {1, 0, 2, 1}}), (std::vector<float>{0, 0}));
    }

    TEST(SignScale, IsLifeSizeUpCloseAndCapped)
    {
        EXPECT_FLOAT_EQ(SignScale(0), 1);
        EXPECT_FLOAT_EQ(SignScale(9), 1);
        EXPECT_FLOAT_EQ(SignScale(18), 2);
        EXPECT_FLOAT_EQ(SignScale(1000), 4);
    }

    TEST(LayoutSigns, FacesTheCamera)
    {
        const View v = FrontView();
        const auto quads = LayoutSigns({SignAt({0, 0, 0})}, v.viewProj, v.eye, v.right, v.up);
        ASSERT_EQ(quads.size(), 1u);
        // Width runs along the camera's right, height along its up.
        EXPECT_NEAR(quads[0].axisU[0], 0.5f, 1e-5f);
        EXPECT_NEAR(quads[0].axisU[1], 0, 1e-5f);
        EXPECT_NEAR(Dot({quads[0].axisV[0], quads[0].axisV[1], quads[0].axisV[2]}, v.up), 0.15f, 1e-5f);
    }

    TEST(LayoutSigns, StandsOnItsBase)
    {
        const View v = FrontView();
        const auto quads = LayoutSigns({SignAt({1, 0.4f, 0})}, v.viewProj, v.eye, v.right, v.up);
        // Bottom edge at the base: center minus half the height.
        const Vec3 bottom = Vec3{quads[0].center[0], quads[0].center[1], quads[0].center[2]} -
            Vec3{quads[0].axisV[0], quads[0].axisV[1], quads[0].axisV[2]};
        EXPECT_NEAR(bottom.x, 1, 1e-5f);
        EXPECT_NEAR(bottom.y, 0.4f, 1e-5f);
        EXPECT_NEAR(bottom.z, 0, 1e-5f);
    }

    TEST(LayoutSigns, LiftsTheFartherOfTwoOverlappingSigns)
    {
        const View v = FrontView();
        // The second stands right behind the first, so it would hide behind it.
        const auto quads = LayoutSigns({SignAt({0, 0, -0.3f}), SignAt({0, 0, 0})}, v.viewProj, v.eye, v.right, v.up);
        ASSERT_EQ(quads.size(), 2u);
        EXPECT_GT(CenterY(quads[0]), CenterY(quads[1]) + 0.2f);
    }

    TEST(LayoutSigns, LeavesSignsFarApartWhereTheyAre)
    {
        const View v = FrontView();
        const auto quads = LayoutSigns({SignAt({-2, 0, 0}), SignAt({2, 0, 0})}, v.viewProj, v.eye, v.right, v.up);
        EXPECT_NEAR(CenterY(quads[0]), CenterY(quads[1]), 1e-5f);
    }

    TEST(LayoutSigns, GrowsFarAway)
    {
        const View near = FrontView(6);
        const View far = FrontView(40);
        const float nearWidth = LayoutSigns({SignAt({0, 0, 0})}, near.viewProj, near.eye, near.right, near.up)[0].axisU[0];
        const float farWidth = LayoutSigns({SignAt({0, 0, 0})}, far.viewProj, far.eye, far.right, far.up)[0].axisU[0];
        EXPECT_GT(farWidth, nearWidth * 3);
    }

    TEST(LayoutSigns, IgnoresSignsBehindTheCamera)
    {
        const View v = FrontView();
        // One behind the eye must not push the visible one around.
        const auto alone = LayoutSigns({SignAt({0, 0, 0})}, v.viewProj, v.eye, v.right, v.up);
        const auto both = LayoutSigns({SignAt({0, 0, 0}), SignAt({0, 2, 12})}, v.viewProj, v.eye, v.right, v.up);
        EXPECT_NEAR(CenterY(both[0]), CenterY(alone[0]), 1e-5f);
    }
}
