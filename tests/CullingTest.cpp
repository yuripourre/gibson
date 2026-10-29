#include "Culling.h"

#include <gtest/gtest.h>

namespace Gibson
{
    namespace
    {
        // From (0, 5, 10) toward the origin, a quarter turn wide.
        const Vec3 Eye{0, 5, 10};
        const Frustum View = FrustumFrom(Perspective(Pi / 4, 1.5f, 0.1f, 200) * LookAt(Eye, {0, 0, 0}, {0, 1, 0}));

        InstanceRange Range(Vec3 center, uint32_t first, uint32_t count)
        {
            return {{center.x - 0.5f, center.y, center.z - 0.5f}, {center.x + 0.5f, center.y + 1, center.z + 0.5f}, first, count};
        }
    }

    TEST(Culling, SeesWhatIsInFront)
    {
        EXPECT_TRUE(BoxVisible(View, {-0.5f, 0, -0.5f}, {0.5f, 1, 0.5f}, Eye, 100));
        // Far off to the side, behind the camera, and beyond the far plane.
        EXPECT_FALSE(BoxVisible(View, {60, 0, -1}, {61, 1, 0}, Eye, 100));
        EXPECT_FALSE(BoxVisible(View, {-1, 0, 20}, {1, 1, 22}, Eye, 100));
        EXPECT_FALSE(BoxVisible(View, {-1, 0, -400}, {1, 1, -399}, Eye, 1000));
    }

    TEST(Culling, ABoxAcrossTheEdgeStillShows)
    {
        // Mostly off screen to the right, but its left end is in view.
        EXPECT_TRUE(BoxVisible(View, {0, 0, -1}, {80, 1, 0}, Eye, 100));
    }

    TEST(Culling, TheFogHidesWhatIsFarAway)
    {
        EXPECT_TRUE(BoxVisible(View, {-1, 0, -30}, {1, 1, -29}, Eye, 60));
        EXPECT_FALSE(BoxVisible(View, {-1, 0, -80}, {1, 1, -79}, Eye, 60));
    }

    TEST(Culling, MergesNeighboursIntoRuns)
    {
        const std::vector<InstanceRange> ranges{Range({0, 0, 0}, 0, 2), Range({1, 0, 0}, 2, 3), Range({300, 0, 0}, 5, 4),
            Range({-1, 0, 0}, 9, 1)};
        using Runs = std::vector<std::pair<uint32_t, uint32_t>>;
        EXPECT_EQ(VisibleRuns(ranges, View, Eye, 100, 10), (Runs{{0, 5}, {9, 1}}));
        // Instances past the ranges are always drawn.
        EXPECT_EQ(VisibleRuns(ranges, View, Eye, 100, 12), (Runs{{0, 5}, {9, 3}}));
        // No ranges: everything, in one draw.
        EXPECT_EQ(VisibleRuns({}, View, Eye, 100, 7), (Runs{{0, 7}}));
        EXPECT_TRUE(VisibleRuns({}, View, Eye, 100, 0).empty());
    }

    TEST(Culling, BoxesAroundBlocks)
    {
        struct Block
        {
            float position[3];
            float scale[3];
        };
        const std::vector<Block> blocks{{{0, 0, 0}, {1, 2, 1}}, {{4, 1, 0}, {2, 1, 2}}};
        const InstanceRange range = RangeAround(blocks, 0, 2, 0);
        EXPECT_FLOAT_EQ(range.min.x, -0.5f);
        EXPECT_FLOAT_EQ(range.max.x, 5);
        EXPECT_FLOAT_EQ(range.max.y, 2);
        EXPECT_FLOAT_EQ(range.min.z, -1);
        EXPECT_EQ(range.count, 2u);
    }
}
