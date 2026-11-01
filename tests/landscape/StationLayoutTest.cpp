#include "parts/IslandBuilder.h"
#include "parts/PeerSlots.h"
#include "River.h"
#include "Station.h"

#include <gtest/gtest.h>

namespace Gibson
{
    TEST(StationLayout, LocalAndIslandShareTheSameRelativeOffsets)
    {
        const StationScale local = LocalScale();
        const StationScale island = IslandScale();
        EXPECT_FLOAT_EQ(local.memoryX / local.size, island.memoryX / island.size);
        EXPECT_FLOAT_EQ(local.diskX / local.size, island.diskX / island.size);
        EXPECT_FLOAT_EQ(local.diskStep / local.size, island.diskStep / island.size);
        EXPECT_FLOAT_EQ(local.pieceZ, island.pieceZ);
        EXPECT_GT(local.padWidth, island.padWidth);
        EXPECT_GT(local.tankWidth, island.tankWidth);
    }

    TEST(StationLayout, IslandCenterTracksTheRiverNearBank)
    {
        const District district{0, 0, 40};
        const Vec3 center = IslandCenter(district, 0, PeerSlots::MaxDoors);
        EXPECT_GT(IslandFrontEdge(center), RiverNearEdge(district));
        EXPECT_LT(center.z, district.oz);
    }
}
