#include "Camera.h"

#include "Entries.h"

#include <gtest/gtest.h>

namespace Gibson
{
    using TestSupport::TestFormats;
    TEST(Camera, HomePoseFramesTheLayout)
    {
        Layout layout;
        layout.width = 10;
        layout.depth = 5;
        layout.centerX = 2;
        layout.centerZ = -1;
        const CameraPose pose = Camera::HomePose(layout);
        EXPECT_FLOAT_EQ(pose.target.x, 2);
        EXPECT_FLOAT_EQ(pose.target.z, -1 + 5 * 0.06f);
        EXPECT_FLOAT_EQ(pose.radius, 10 * 1.35f + 4);
        EXPECT_FLOAT_EQ(pose.alpha, Camera::DefaultAlpha);
    }

    TEST(Camera, HomePoseStaysWithinBounds)
    {
        Layout tiny;
        EXPECT_FLOAT_EQ(Camera::HomePose(tiny).radius, 11);
        Layout huge;
        huge.width = 1000;
        EXPECT_FLOAT_EQ(Camera::HomePose(huge).radius, 180);
    }

    TEST(Camera, FlyToLandsAndCallsBack)
    {
        Camera camera;
        CameraPose to = camera.pose;
        to.target = {4, 0, -3};
        to.radius = 8;
        bool landed = false;
        camera.FlyTo(to, 0.5f, [&]() { landed = true; });
        EXPECT_TRUE(camera.Step(0.25f));
        EXPECT_FALSE(landed);
        camera.Step(0.3f);
        EXPECT_TRUE(landed);
        EXPECT_FLOAT_EQ(camera.pose.target.x, 4);
        EXPECT_FLOAT_EQ(camera.pose.radius, 8);
    }

    TEST(Camera, FlyToTakesTheShortWayRound)
    {
        Camera camera;
        camera.pose.alpha = Camera::DefaultAlpha + 4 * Pi;
        CameraPose to = camera.pose;
        to.alpha = Camera::DefaultAlpha + 0.1f;
        camera.FlyTo(to, 0.1f);
        camera.Step(0.2f);
        EXPECT_NEAR(camera.pose.alpha, Camera::DefaultAlpha + 4 * Pi + 0.1f, 1e-4f);
    }

    TEST(Camera, ZoomStaysWithinItsRange)
    {
        Camera camera;
        camera.Zoom(-1000);
        for (int i = 0; i < 200; ++i)
        {
            camera.Step(1 / 60.0f);
        }
        EXPECT_GE(camera.pose.radius, Camera::MinRadius);
        camera.Zoom(1000);
        for (int i = 0; i < 400; ++i)
        {
            camera.Step(1 / 60.0f);
        }
        EXPECT_LE(camera.pose.radius, Camera::MaxRadius);
    }

    TEST(Camera, InertiaSettles)
    {
        Camera camera;
        camera.Orbit(50, 0);
        bool moving = true;
        for (int i = 0; i < 2000 && moving; ++i)
        {
            moving = camera.Step(1 / 60.0f);
        }
        EXPECT_FALSE(moving);
    }

    TEST(Camera, WalkingStandsInFrontOfTheTarget)
    {
        Camera camera;
        camera.pose.target = {1, 0, 2};
        camera.SetWalking(true);
        EXPECT_TRUE(camera.Walking());
        EXPECT_FLOAT_EQ(camera.walk.eye.y, Camera::EyeHeight);
        // Default alpha puts the camera on +z, so the walker stands on +z too.
        EXPECT_NEAR(camera.walk.eye.x, 1, 1e-4f);
        EXPECT_GT(camera.walk.eye.z, 2);
    }

    TEST(Camera, WalkingIsPushedOutOfBlocks)
    {
        Camera camera;
        // Walking starts 7.2 units in front of the target: here, inside the block.
        camera.pose.target = {0, 0, 0.1f - 7.2f};
        camera.SetObstacles({{0, 0, 1, 2}});
        camera.SetWalking(true);
        // Out through the nearest side, the front.
        EXPECT_GT(camera.walk.eye.z, 1);
        EXPECT_NEAR(camera.walk.eye.x, 0, 1e-4f);
    }

    TEST(Camera, WalkingOverLowBlocksIsAllowed)
    {
        Camera camera;
        camera.pose.target = {0, 0, 0.1f - 7.2f};
        // Well below eye height, so the walker passes over it.
        camera.SetObstacles({{0, 0, 1, 0.5f}});
        camera.SetWalking(true);
        EXPECT_NEAR(camera.walk.eye.z, 0.1f, 1e-4f);
    }

    TEST(ObstaclesFor, CoversEachItem)
    {
        Entry entry;
        entry.name = "a";
        const Layout layout = PlacedLayout({entry}, {{2, 3}}, TestFormats());
        const auto obstacles = ObstaclesFor(layout);
        ASSERT_EQ(obstacles.size(), 1u);
        EXPECT_FLOAT_EQ(obstacles[0].x, 2);
        EXPECT_FLOAT_EQ(obstacles[0].half, layout.items[0].footprint / 2);
        EXPECT_FLOAT_EQ(obstacles[0].top, layout.items[0].top);
    }
}
