#include "camera/Flight.h"
#include "camera/Glide.h"
#include "camera/OrbitInertia.h"
#include "camera/Walker.h"

#include <gtest/gtest.h>

namespace Gibson
{
    namespace
    {
        CameraPose Start()
        {
            return {{0, 0, 0}, Pi / 2, 0.8f, 10};
        }

        int StepsUntilStill(OrbitInertia& inertia, CameraPose& pose)
        {
            int steps = 0;
            while (inertia.Step(1 / 60.0f, pose) && steps < 1000)
            {
                ++steps;
            }
            return steps;
        }
    }

    TEST(OrbitInertia, ADragCarriesOnThenStops)
    {
        OrbitInertia inertia;
        CameraPose pose = Start();
        inertia.Orbit(100, 0);
        const int steps = StepsUntilStill(inertia, pose);
        EXPECT_GT(steps, 5);
        EXPECT_LT(steps, 1000);
        EXPECT_GT(pose.alpha, Pi / 2);
        const float settled = pose.alpha;
        EXPECT_FALSE(inertia.Step(1 / 60.0f, pose));
        EXPECT_FLOAT_EQ(pose.alpha, settled);
    }

    TEST(OrbitInertia, ZoomScalesThePanFollowsTheZoom)
    {
        OrbitInertia inertia;
        CameraPose pose = Start();
        inertia.Zoom(-1);
        StepsUntilStill(inertia, pose);
        EXPECT_LT(pose.radius, 10);
        // The same drag pans further when zoomed out.
        OrbitInertia nearPan, farPan;
        CameraPose nearPose = Start(), farPose = Start();
        farPose.radius = 100;
        nearPan.Pan(50, 0, nearPose.radius);
        farPan.Pan(50, 0, farPose.radius);
        StepsUntilStill(nearPan, nearPose);
        StepsUntilStill(farPan, farPose);
        EXPECT_GT(std::fabs(farPose.target.x), 5 * std::fabs(nearPose.target.x));
    }

    TEST(OrbitInertia, StopHaltsAtOnce)
    {
        OrbitInertia inertia;
        CameraPose pose = Start();
        inertia.Orbit(100, 100);
        inertia.Stop();
        EXPECT_FALSE(inertia.Step(1 / 60.0f, pose));
        EXPECT_FLOAT_EQ(pose.alpha, Pi / 2);
    }

    TEST(Glide, EasesIntoTheKeysAndComesToRest)
    {
        Glide glide;
        glide.Set(1, 0, 0, 0, false);
        EXPECT_TRUE(glide.Held());
        EXPECT_TRUE(glide.Step(0.1f, 5));
        CameraPose pose = Start();
        glide.Move(0.1f, pose);
        // Facing -z from +z: forward moves the target toward -z.
        EXPECT_LT(pose.target.z, 0);
        glide.Set(0, 0, 0, 0, false);
        EXPECT_FALSE(glide.Held());
        int steps = 0;
        while (glide.Step(1 / 60.0f, 5) && steps < 1000)
        {
            ++steps;
        }
        EXPECT_LT(steps, 1000);
    }

    TEST(Glide, FastGoesFurther)
    {
        Glide slow, fast;
        slow.Set(1, 0, 0, 0, false);
        fast.Set(1, 0, 0, 0, true);
        for (int i = 0; i < 30; ++i)
        {
            slow.Step(1 / 60.0f, 5);
            fast.Step(1 / 60.0f, 5);
        }
        WalkPose a{{0, 1.6f, 0}, -Pi / 2, 0}, b = a;
        slow.Move(1, a, 0.35f, 40);
        fast.Move(1, b, 0.35f, 40);
        EXPECT_LT(b.eye.z, a.eye.z);
    }

    TEST(Glide, RisingStaysWithinBounds)
    {
        Glide glide;
        glide.Set(0, 0, 0, 1, true);
        for (int i = 0; i < 120; ++i)
        {
            glide.Step(1 / 60.0f, 5);
        }
        WalkPose walk{{0, 1.6f, 0}, 0, 0};
        glide.Move(100, walk, 0.35f, 40);
        EXPECT_FLOAT_EQ(walk.eye.y, 40);
    }

    TEST(Flight, EasesToItsTargetAndCallsBackOnce)
    {
        int landed = 0;
        CameraPose pose = Start();
        CameraPose to = Start();
        to.radius = 20;
        Flight flight{pose, to, 0.5f, [&] { ++landed; }};
        EXPECT_FALSE(flight.Step(0.25f, pose));
        EXPECT_FLOAT_EQ(pose.radius, 15);
        EXPECT_TRUE(flight.Step(0.5f, pose));
        EXPECT_FLOAT_EQ(pose.radius, 20);
        flight.TakeDone()();
        EXPECT_FALSE(flight.TakeDone());
        EXPECT_EQ(landed, 1);
    }

    TEST(Flight, TakesTheShortWayRound)
    {
        CameraPose pose = Start();
        pose.alpha = Pi / 2 + 4 * Pi;
        Flight flight{pose, Start(), 1, {}};
        flight.Step(1, pose);
        EXPECT_NEAR(pose.alpha, Pi / 2 + 4 * Pi, 1e-4f);
        EXPECT_FLOAT_EQ(EaseInOutCubic(0.5f), 0.5f);
    }

    TEST(Walker, LooksAroundWithinLimits)
    {
        WalkPose walk{{0, 1.6f, 0}, 0, 0};
        Look(walk, 100, 0);
        EXPECT_GT(walk.yaw, 0);
        Look(walk, 0, -100000);
        EXPECT_LT(walk.pitch, Pi / 2);
        EXPECT_NEAR(Length(WalkDirection(walk)), 1, 1e-5f);
    }

    TEST(Walker, IsPushedOutOfBlocksButNotLowOnes)
    {
        const std::vector<Obstacle> obstacles{{0, 0, 1, 2}};
        Vec3 inside{0.2f, 1.6f, 0};
        PushOutOfObstacles(inside, obstacles);
        EXPECT_GT(std::fabs(inside.x), 1);
        Vec3 grazing{1.1f, 1.6f, 0};
        PushOutOfObstacles(grazing, obstacles);
        EXPECT_GE(grazing.x, 1.3f);
        // Up above the block: no push.
        Vec3 above{0.2f, 3, 0};
        PushOutOfObstacles(above, obstacles);
        EXPECT_FLOAT_EQ(above.x, 0.2f);
    }
}
