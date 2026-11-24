#include "parts/IslandBuilder.h"
#include "parts/PeerSlots.h"
#include "Apps.h"
#include "ContainerYard.h"
#include "Obelisk.h"
#include "River.h"
#include "Station.h"
#include "VideoTank.h"
#include "Wall.h"

#include <gtest/gtest.h>

#include <cmath>
#include <set>

namespace Gibson
{
    TEST(PadRim, ALitPadsRimShinesInTheTraceColor)
    {
        for (bool dark : {true, false})
        {
            const Signals& signals = SignalsFor(dark);
            const PadRim lit = PadRimFor(signals, true);
            EXPECT_GT(lit.glow, 0);
            EXPECT_FLOAT_EQ(lit.color.x, signals.trace.x);
            EXPECT_FLOAT_EQ(lit.color.z, signals.trace.z);
            // Strain turns it to hot, by way of up, never grey.
            EXPECT_FLOAT_EQ(PadRimFor(signals, true, 1).color.x, signals.hot.x);
            EXPECT_FLOAT_EQ(PadRimFor(signals, true, 0.5f).color.y, signals.up.y);
            // A computer that is away keeps a dim rim that does not shine.
            EXPECT_FLOAT_EQ(PadRimFor(signals, false).glow, 0);
        }
    }

    TEST(PadRim, ThePadIsItsRimAndTheDeckLiesInsideIt)
    {
        const StationScale scale = IslandScale();
        LandGeometry out;
        BuildStationPad(1, 2, scale, {{0, 1, 1}, 0.8f}, out);
        BuildPadDeck(1, 2, scale.padWidth, scale.padDepth, scale, SignalsFor(true), out);
        ASSERT_EQ(out.blocks.size(), 2u);
        EXPECT_FLOAT_EQ(out.blocks[0].emissive, 0.8f);
        EXPECT_EQ(out.pads.size(), 1u);
        // The deck is flush with the pad's top and leaves the rim showing around it.
        EXPECT_NEAR(out.blocks[1].position[1] + out.blocks[1].scale[1], scale.padHeight, 0.002f);
        EXPECT_LT(out.blocks[1].scale[0], out.blocks[0].scale[0]);
        EXPECT_LT(out.blocks[1].scale[2], out.blocks[0].scale[2]);
        EXPECT_FLOAT_EQ(out.blocks[1].emissive, 0);
    }

    TEST(StationLayout, TheLocalPadIsBiggerThanAnIsland)
    {
        const StationScale local = LocalScale();
        const StationScale island = IslandScale();
        EXPECT_GT(local.padWidth, island.padWidth);
        EXPECT_GT(local.tankWidth, island.tankWidth);
    }

    TEST(StationLayout, LocalTanksStandApartAndClearOfTheCores)
    {
        const StationScale local = LocalScale();
        // Each tank clears its neighbour.
        EXPECT_GT(local.diskStep, local.tankWidth);
        EXPECT_GT(std::fabs(local.swapGapX), local.tankWidth);
        EXPECT_GT(std::fabs(LocalVideoX(false) - local.memoryX), local.tankWidth);
        // The nearest clear the outer ring of pillars (radius 1.5, up to 0.3 wide).
        const float ring = 1.5f + 0.15f;
        EXPECT_GT(-local.memoryX - local.tankWidth / 2, ring);
        EXPECT_GT(local.diskX - local.tankWidth / 2, ring);
    }

    TEST(StationLayout, VideoTakesTheSwapPlaceWithoutSwap)
    {
        const StationScale local = LocalScale();
        EXPECT_FLOAT_EQ(LocalVideoX(false), local.memoryX + local.swapGapX);
        EXPECT_FLOAT_EQ(LocalVideoX(true), local.memoryX + 2 * local.swapGapX);
    }

    TEST(StationLayout, ThePadFitsWhatStandsOnIt)
    {
        const StationScale local = LocalScale();
        District small, large;
        SystemSnapshot few;
        few.disks = {{"/", 1, 1, 0}};
        FitStation(small, few);
        EXPECT_FLOAT_EQ(small.padLeft, StationMinHalfWidth);
        EXPECT_FLOAT_EQ(small.padRight, StationMinHalfWidth);

        SystemSnapshot many;
        many.swapTotal = 1;
        many.gpus = {{"big", 0, 2}, {"small", 0, 1}};
        many.disks.assign(6, Disk{"/", 1, 1, 0});
        FitStation(large, many);
        // Both GPUs' tanks, each a column further out, are on the pad.
        EXPECT_FLOAT_EQ(LocalVideoX(true, 1), LocalVideoX(true) - local.diskStep);
        EXPECT_GT(large.padLeft, -LocalVideoX(true, 1) + local.tankWidth / 2);
        EXPECT_GT(large.padRight, local.diskX + 5 * local.diskStep + local.tankWidth / 2);
    }

    TEST(StationLayout, AppsAndContainersStandOffThePadAsDeepAsIt)
    {
        const StationScale local = LocalScale();
        District district;
        district.padRight = 7;
        district.padLeft = 6;
        std::set<float> rows;
        for (size_t slot = 0; slot < MaxApps; ++slot)
        {
            const Vec3 place = AppPlace(district, slot);
            EXPECT_GT(place.x - 0.25f, district.ox + district.padRight);
            EXPECT_LT(place.x + 0.25f, AppWireGutterX(district));
            EXPECT_LT(std::fabs(place.z - district.oz), local.padDepth / 2);
            rows.insert(place.z);
        }
        EXPECT_EQ(rows.size(), 4u);

        std::vector<LandContainer> containers(MaxContainers);
        for (LandContainer& container : containers)
        {
            container.name = "box";
            container.height = 1;
        }
        LandGeometry out;
        BuildContainers(district, containers, true, out);
        for (const BlockInstance& block : out.blocks)
        {
            EXPECT_LT(block.position[0] + block.scale[0] / 2, district.ox - district.padLeft);
            EXPECT_LT(std::fabs(block.position[2] - district.oz), local.padDepth / 2);
        }
    }

    TEST(StationLayout, PortsStandInARowOnThePad)
    {
        const StationScale local = LocalScale();
        const District district;
        std::vector<std::string> ports;
        for (size_t i = 0; i < MaxListening; ++i)
        {
            ports.push_back(std::to_string(1000 + i));
        }
        LandGeometry out;
        BuildSockets(district, ports, {}, true, out);
        ASSERT_EQ(out.blocks.size(), 2 * MaxListening);
        std::set<float> columns;
        for (size_t i = 1; i < out.blocks.size(); i += 2)
        {
            const BlockInstance& plate = out.blocks[i];
            EXPECT_FLOAT_EQ(plate.position[2], out.blocks[1].position[2]);
            EXPECT_GT(plate.position[1], local.padHeight);
            EXPECT_LT(plate.position[2] + plate.scale[2] / 2, district.oz + local.padDepth / 2);
            EXPECT_LT(std::fabs(plate.position[0] - district.ox) + plate.scale[0] / 2, StationMinHalfWidth);
            columns.insert(plate.position[0]);
        }
        EXPECT_EQ(columns.size(), MaxListening);
    }

    TEST(StationLayout, LabelsOnThePadStandAboveIt)
    {
        const StationScale local = LocalScale();
        const LandLabel label = PadLabel("ram", 0, 0, TankLabelHeight, {});
        EXPECT_TRUE(label.upright);
        EXPECT_GE(label.y - label.height / 2, local.padHeight);
    }

    TEST(StationLayout, TheAppWiresLeaveRightPastTheColumnsInUse)
    {
        District district;
        std::vector<LandApp> apps(MaxApps);
        EXPECT_EQ(AppColumnsUsed(apps), 0u);
        apps[5].name = "one";
        EXPECT_EQ(AppColumnsUsed(apps), 2u);
        district.appColumns = AppColumnsUsed(apps);
        EXPECT_GT(AppWireGutterX(district), AppPlace(district, 5).x + 0.25f);
        EXPECT_LT(AppWireGutterX(district), AppPlace(district, 8).x);
    }

    TEST(StationLayout, ATankOpensAroundAFillThatGlowsWithHowFullItIs)
    {
        LandGeometry low, high;
        BuildTank({0, 0, 0}, 1, 2, 0.5f, 0.1f, 0.1f, {0.2f, 0.2f, 0.2f}, {0, 1, 0}, low);
        BuildTank({0, 0, 0}, 1, 2, 0.5f, 0.1f, 0.9f, {0.2f, 0.2f, 0.2f}, {0, 1, 0}, high);
        ASSERT_EQ(low.blocks.size(), 6u);
        EXPECT_GT(high.blocks[1].emissive, low.blocks[1].emissive);
        EXPECT_GT(high.blocks[1].scale[1], low.blocks[1].scale[1]);
        // The fill stays inside the frame, and below its cap.
        EXPECT_LT(high.blocks[1].position[1] + high.blocks[1].scale[1], 2.0f);
        EXPECT_LT(high.blocks[1].scale[0], 1.0f);
    }

    TEST(LandShadows, FallOnThePadWhatStandsOnIt)
    {
        const std::vector<LandPad> pads{{-5, 5, -5, 5, 0.16f}};
        const std::vector<ShadowInstance> shadows = LandShadows({Block(0, 0.16f, 0, 1, 2, 1, {1, 1, 1}), Block(9, 0, 0, 1, 2, 1, {1, 1, 1}), Block(0, 1, 0, 1, 2, 1, {1, 1, 1})}, pads);
        ASSERT_EQ(shadows.size(), 2u);
        EXPECT_FLOAT_EQ(shadows[0].y, 0.16f);
        EXPECT_FLOAT_EQ(shadows[1].y, 0);
    }

    TEST(LandGlows, LightThePadUnderWhatShines)
    {
        const std::vector<LandPad> pads{{-5, 5, -5, 5, 0.16f}};
        const std::vector<GlowInstance> glows = LandGlows({Lit(Block(0, 1, 0, 1, 1, 1, {1, 1, 1}), 1), Lit(Block(9, 1, 0, 1, 1, 1, {1, 1, 1}), 1)}, pads);
        ASSERT_EQ(glows.size(), 2u);
        EXPECT_FLOAT_EQ(glows[0].y, 0.16f);
        EXPECT_FLOAT_EQ(glows[1].y, 0);
    }

    TEST(DiskLabelName, KeepsTheLastPartOfThePathShort)
    {
        EXPECT_EQ(DiskLabelName("/"), "/");
        EXPECT_EQ(DiskLabelName("/home"), "home");
        EXPECT_EQ(DiskLabelName("/boot/efi"), "efi");
        EXPECT_EQ(DiskLabelName("/mnt/data/"), "data");
        EXPECT_EQ(DiskLabelName("/run/media/me/photos-2024"), "photos-…");
    }

    TEST(StationLayout, IslandDisksStandApartOnThePad)
    {
        const StationScale island = IslandScale();
        EXPECT_GT(island.diskStep, island.tankWidth);
        const float pyramidHalf = PyramidBaseWidth * island.size / 2.0f;
        EXPECT_GT(island.diskX - island.tankWidth / 2, pyramidHalf);
        const float last = island.diskX + static_cast<float>(island.maxDisks - 1) * island.diskStep;
        EXPECT_LT(last + island.tankWidth / 2, island.padWidth / 2);
        // Memory and video stay on the pad as well.
        EXPECT_GT(island.videoX - island.tankWidth / 2, -island.padWidth / 2);
        // The last GPU tank an island shows is on its pad too.
        EXPECT_GT(island.videoX - static_cast<float>(MaxIslandGpus - 1) * island.diskStep - island.tankWidth / 2, -island.padWidth / 2);
        EXPECT_GT(std::fabs(island.videoX - island.memoryX), island.tankWidth);

        const District district;
        const Vec3 first = IslandCenter(district, 0, 2);
        const Vec3 second = IslandCenter(district, 1, 2);
        EXPECT_GT(second.x - first.x, island.padWidth);
    }

    TEST(StationLayout, IslandCenterTracksTheRiverNearBank)
    {
        const District district{0, 0, 40};
        const Vec3 center = IslandCenter(district, 0, PeerSlots::MaxDoors);
        EXPECT_GT(IslandFrontEdge(center), RiverNearEdge(district));
        EXPECT_LT(center.z, district.oz);
    }
}
