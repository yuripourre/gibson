#include "WorldPlacement.h"

#include <gtest/gtest.h>

#include <cmath>

namespace Gibson
{
    namespace
    {
        constexpr float Spacing = 2.3f;

        WorldObject At(float x, float z)
        {
            WorldObject object;
            object.x = x;
            object.z = z;
            return object;
        }

        float Distance(std::pair<float, float> spot, const WorldObject& object)
        {
            return std::hypot(spot.first - object.x, spot.second - object.z);
        }
    }

    TEST(WorldPlacement, AFreeSpotIsUsedAsIs)
    {
        const std::vector<WorldObject> objects{At(0, 0)};
        EXPECT_EQ(WorldPlacement(objects).FreeSpot(10, 10), (std::pair<float, float>{10, 10}));
    }

    TEST(WorldPlacement, ATakenSpotMovesToTheNearestFreeOne)
    {
        const std::vector<WorldObject> objects{At(0, 0)};
        const auto spot = WorldPlacement(objects).FreeSpot(0, 0);
        EXPECT_GE(Distance(spot, objects[0]), Spacing);
        EXPECT_LT(Distance(spot, objects[0]), 2 * Spacing);
    }

    TEST(WorldPlacement, TheFrontierOfAnEmptyWorldIsTheOrigin)
    {
        const std::vector<WorldObject> none;
        EXPECT_EQ(WorldPlacement(none).Frontier(), (std::pair<float, float>{0, 0}));
    }

    TEST(WorldPlacement, TheFrontierIsInFrontOfEverything)
    {
        const std::vector<WorldObject> objects{At(0, 0), At(4, 6)};
        const auto spot = WorldPlacement(objects).Frontier();
        EXPECT_GT(spot.second, 4);
    }

    TEST(WorldPlacement, FreeSpotOutsideStaysOutOfThePad)
    {
        const std::vector<WorldObject> objects;
        const auto spot = WorldPlacement(objects).FreeSpotOutside(0, 0, -5, 5, -5, 5);
        const bool outside = spot.first < -5 || spot.first > 5 || spot.second < -5 || spot.second > 5;
        EXPECT_TRUE(outside);
    }
}
