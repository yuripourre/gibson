#include "FigureWalk.h"

#include <gtest/gtest.h>

#include <cmath>

namespace Gibson
{
    namespace
    {
        // An open floor, 40 by 40 around the origin.
        WalkMap OpenFloor()
        {
            return WalkMap(-20, 20, -20, 20, 0.5f);
        }

        float DistanceHome(const FigurePose& pose, float x, float z)
        {
            return std::hypot(pose.x - x, pose.z - z);
        }

        // Runs `seconds` of rebuilds a sixtieth apart and returns the last pose.
        FigurePose Roam(FigureWalkers& walkers, float& now, float seconds, bool roaming, bool recall, float homeX = 0, float homeZ = 0, bool mobile = true)
        {
            FigurePose pose;
            for (float t = 0; t < seconds; t += 1.0f / 60)
            {
                now += 1.0f / 60;
                walkers.Begin(now, roaming, recall);
                pose = walkers.Place("a", homeX, 0, homeZ, mobile);
                walkers.End();
            }
            return pose;
        }
    }

    TEST(WalkMap, SolidsBlockWhatStandsOnTheSurfaceTheyRiseFrom)
    {
        WalkMap map = OpenFloor();
        map.AddSurface(-2, 2, -2, 2, 0.16f);
        map.AddSolid(-1, 1, -1, 1, 0.16f, 1.0f);
        // A low slab (the pad itself) and one hanging well over the surface do not block.
        map.AddSolid(5, 6, 5, 6, 0, 0.16f);
        map.AddSolid(8, 9, 8, 9, 1.0f, 1.5f);
        EXPECT_FALSE(map.Free(0, 0));
        EXPECT_TRUE(map.Free(1.5f, 1.5f));
        EXPECT_FLOAT_EQ(map.HeightAt(1.5f, 1.5f), 0.16f);
        EXPECT_TRUE(map.Free(5.5f, 5.5f));
        EXPECT_TRUE(map.Free(8.5f, 8.5f));
        EXPECT_FALSE(map.Free(30, 0));
        EXPECT_FALSE(map.SegmentFree(-3, 0, 3, 0));
        EXPECT_TRUE(map.SegmentFree(-3, 3, 3, 3));
    }

    TEST(FigureWalkers, StayHomeWhenNotRoaming)
    {
        FigureWalkers walkers;
        walkers.SetMap(OpenFloor());
        float now = 0;
        const FigurePose pose = Roam(walkers, now, 10, false, false, 3, 4);
        EXPECT_FLOAT_EQ(pose.x, 3);
        EXPECT_FLOAT_EQ(pose.z, 4);
        EXPECT_FALSE(pose.walking);
        EXPECT_FALSE(walkers.AnyAway());
    }

    TEST(FigureWalkers, WanderOffAndStayInFreeCells)
    {
        FigureWalkers walkers;
        WalkMap map = OpenFloor();
        map.AddSolid(-20, 20, 4, 6, 0, 2);
        walkers.SetMap(map);
        float now = 0;
        bool left = false;
        for (int i = 0; i < 60; ++i)
        {
            const FigurePose pose = Roam(walkers, now, 1, true, false);
            left = left || DistanceHome(pose, 0, 0) > 1;
            EXPECT_TRUE(pose.z < 4 || DistanceHome(pose, 0, 0) <= 1) << pose.z;
            EXPECT_TRUE(std::fabs(pose.x) <= 20 && pose.z >= -20);
        }
        EXPECT_TRUE(left);
        EXPECT_TRUE(walkers.AnyMobile());
    }

    TEST(FigureWalkers, RunHomeWhileRecalledAndWanderAgainAfter)
    {
        FigureWalkers walkers;
        walkers.SetMap(OpenFloor());
        float now = 0;
        Roam(walkers, now, 40, true, false);
        ASSERT_TRUE(walkers.AnyAway());
        const FigurePose home = Roam(walkers, now, 12, true, true);
        EXPECT_LT(DistanceHome(home, 0, 0), 0.05f);
        // And it faces forward again, as it first stood.
        EXPECT_NEAR(home.yaw, 0, 0.01f);
        EXPECT_FALSE(walkers.AnyAway());
        bool left = false;
        for (int i = 0; i < 40; ++i)
        {
            left = left || DistanceHome(Roam(walkers, now, 1, true, false), 0, 0) > 1;
        }
        EXPECT_TRUE(left);
    }

    TEST(FigureWalkers, KeepToTheirBoundsAndMoveInsideThem)
    {
        FigureWalkers walkers;
        walkers.SetMap(OpenFloor());
        const FigureBounds pad{-2, 2, -1, 1, true};
        float now = 0;
        bool moved = false;
        for (int i = 0; i < 90; ++i)
        {
            for (float t = 0; t < 1; t += 1.0f / 60)
            {
                now += 1.0f / 60;
                walkers.Begin(now, true, false);
                const FigurePose pose = walkers.Place("w", 0, 0, 0, true, pad);
                walkers.End();
                EXPECT_TRUE(pose.x >= -2 && pose.x <= 2 && pose.z >= -1 && pose.z <= 1) << pose.x << "," << pose.z;
                moved = moved || DistanceHome(pose, 0, 0) > 0.5f;
            }
        }
        EXPECT_TRUE(moved);
    }

    TEST(FigureWalkers, StopWhereAFigureCannotWalk)
    {
        FigureWalkers walkers;
        walkers.SetMap(OpenFloor());
        float now = 0;
        const FigurePose pose = Roam(walkers, now, 30, true, false, 2, 2, false);
        EXPECT_FLOAT_EQ(pose.x, 2);
        EXPECT_FLOAT_EQ(pose.z, 2);
    }

    TEST(FigureWalkers, NeverJumpOverALongPause)
    {
        FigureWalkers walkers;
        walkers.SetMap(OpenFloor());
        walkers.Begin(0, true, false);
        walkers.Place("a", 0, 0, 0, true);
        walkers.End();
        // A clock that jumped forward moves a figure by one step's worth at most.
        walkers.Begin(500, true, true);
        const FigurePose pose = walkers.Place("a", 0, 0, 0, true);
        walkers.End();
        EXPECT_LT(DistanceHome(pose, 0, 0), 0.5f);
    }

    TEST(FigureWalkers, ForgetFiguresThatAreGone)
    {
        FigureWalkers walkers;
        walkers.SetMap(OpenFloor());
        walkers.Begin(0, true, false);
        walkers.Place("a", 1, 0, 1, true);
        walkers.End();
        EXPECT_TRUE(walkers.AnyMobile());
        walkers.Begin(0.1f, true, false);
        walkers.End();
        EXPECT_FALSE(walkers.AnyMobile());
    }
}
