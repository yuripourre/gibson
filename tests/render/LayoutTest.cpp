#include "Layout.h"

#include "Entries.h"
#include "ModelMesh.h"

#include <gtest/gtest.h>
#include <memory>

namespace Gibson
{
    using TestSupport::TestFormats;
    using TestSupport::MakeEntry;

    TEST(SortEntries, PutsFoldersFirstThenByName)
    {
        std::vector<Entry> entries{MakeEntry("b.txt"), MakeEntry("Zeta", "folder"), MakeEntry("a.txt"), MakeEntry("Alpha", "folder")};
        SortEntries(entries, TestFormats());
        std::vector<std::string> names;
        for (const Entry& entry : entries)
        {
            names.push_back(entry.name);
        }
        EXPECT_EQ(names, (std::vector<std::string>{"Alpha", "Zeta", "a.txt", "b.txt"}));
    }

    TEST(ComputeLayout, IsAGridWiderThanDeep)
    {
        std::vector<Entry> entries;
        for (int i = 0; i < 6; ++i)
        {
            entries.push_back(MakeEntry("f" + std::to_string(i)));
        }
        const Layout layout = ComputeLayout(entries, TestFormats());
        EXPECT_EQ(layout.cols, 3);
        EXPECT_EQ(layout.rows, 2);
        ASSERT_EQ(layout.items.size(), 6u);
        EXPECT_FLOAT_EQ(layout.width, 3 * Cell);
    }

    TEST(ComputeLayout, ReadsLeftToRightBackToFront)
    {
        std::vector<Entry> entries;
        for (int i = 0; i < 4; ++i)
        {
            entries.push_back(MakeEntry("f" + std::to_string(i)));
        }
        const Layout layout = ComputeLayout(entries, TestFormats());
        ASSERT_EQ(layout.cols, 3);
        // Centered columns, one cell apart.
        EXPECT_FLOAT_EQ(layout.items[0].x, -Cell);
        EXPECT_FLOAT_EQ(layout.items[1].x, 0);
        EXPECT_FLOAT_EQ(layout.items[2].x, Cell);
        // The second row is nearer the camera (+z), and rows are centered on 0.
        EXPECT_LT(layout.items[0].z, layout.items[3].z);
        EXPECT_FLOAT_EQ(layout.items[0].z, -layout.items[3].z);
        for (size_t i = 0; i < layout.items.size(); ++i)
        {
            EXPECT_EQ(layout.items[i].index, static_cast<int>(i));
        }
    }

    TEST(ComputeLayout, TallRowsGetMoreRoom)
    {
        // Four items: three in the back row, one in front.
        std::vector<Entry> flat{MakeEntry("a"), MakeEntry("b"), MakeEntry("c"), MakeEntry("d")};
        std::vector<Entry> tall = flat;
        tall[3].size = 1e12;
        // A tall block in the front row needs more floor before it, so its name stays visible.
        EXPECT_GT(ComputeLayout(tall, TestFormats()).depth, ComputeLayout(flat, TestFormats()).depth);
    }

    TEST(ComputeLayout, BiggerFilesAreTaller)
    {
        const Layout layout = ComputeLayout({MakeEntry("small", "other", 1000), MakeEntry("big", "other", 1e9)}, TestFormats());
        EXPECT_GT(layout.items[1].top, layout.items[0].top);
    }

    TEST(ComputeLayout, FoldersGetPagesForTheirContents)
    {
        const Layout layout = ComputeLayout({MakeEntry("empty", "folder", 0, 0), MakeEntry("full", "folder", 0, 50)}, TestFormats());
        EXPECT_EQ(layout.items[0].partCount, 1);
        EXPECT_GT(layout.items[1].partCount, 1);
    }

    TEST(ComputeLayout, TheParentDoorIsAGateway)
    {
        Entry door = MakeEntry("↑ Home", "gateway");
        const Layout layout = ComputeLayout({door}, TestFormats());
        const Item& item = layout.items[0];
        EXPECT_EQ(item.partCount, 4);
        // Posts on both sides, taller than a folder.
        EXPECT_LT(item.parts[1].dx, 0);
        EXPECT_GT(item.parts[2].dx, 0);
        EXPECT_GT(item.top, 1);
    }

    TEST(PlacedLayout, StandsItemsWhereTheyWerePut)
    {
        const Layout layout = PlacedLayout({MakeEntry("a"), MakeEntry("b")}, {{-3, 1}, {5, -2}}, TestFormats());
        ASSERT_EQ(layout.items.size(), 2u);
        EXPECT_FLOAT_EQ(layout.items[0].x, -3);
        EXPECT_FLOAT_EQ(layout.items[1].z, -2);
        // Centered on the occupied area.
        EXPECT_FLOAT_EQ(layout.centerX, 1);
        EXPECT_FLOAT_EQ(layout.centerZ, -0.5f);
        EXPECT_EQ(layout.cols, 0);
    }

    TEST(PlacedLayout, EmptyIsCenteredOnTheOrigin)
    {
        const Layout layout = PlacedLayout({}, {}, TestFormats());
        EXPECT_FLOAT_EQ(layout.centerX, 0);
        EXPECT_FLOAT_EQ(layout.centerZ, 0);
        EXPECT_FLOAT_EQ(layout.width, Cell);
    }

    TEST(ShapeOf, MeshEntriesSkipBlocks)
    {
        Entry entry = MakeEntry("ship");
        auto mesh = std::make_shared<ModelMesh>();
        mesh->size = {1.2f, 1.5f, 0.8f};
        entry.mesh = mesh;
        const Shape shape = ShapeOf(entry, TestFormats());
        EXPECT_EQ(shape.partCount, 0);
        EXPECT_FLOAT_EQ(shape.top, 1.5f);
        EXPECT_FLOAT_EQ(shape.footprint, 1.2f);
    }

    TEST(PadBounds, ExpandsByPadding)
    {
        Layout layout = PlacedLayout({MakeEntry("a")}, {{0, 0}}, TestFormats());
        const PadRect pad = PadBounds(layout, 0.5f);
        EXPECT_LT(pad.minX, -0.5f);
        EXPECT_GT(pad.maxX, 0.5f);
    }

    TEST(InsidePad, KnowsTheInterior)
    {
        const PadRect pad{-1, 1, 2, 4};
        EXPECT_TRUE(InsidePad(pad, 0, 3));
        EXPECT_FALSE(InsidePad(pad, 0, 1.5f));
        EXPECT_FALSE(InsidePad(pad, 2, 3));
    }

    TEST(AlignGridTopLeft, PutsTheTopLeftCornerWhereAsked)
    {
        for (int count : {1, 2, 7})
        {
            std::vector<Entry> entries;
            for (int i = 0; i < count; ++i)
            {
                entries.push_back(MakeEntry("e" + std::to_string(i)));
            }
            const Layout grid = AlignGridTopLeft(ComputeLayout(entries, TestFormats()), 5, 10);
            float minX = 1e30f, minZ = 1e30f;
            for (const Item& item : grid.items)
            {
                minX = std::min(minX, item.x - item.footprint / 2);
                minZ = std::min(minZ, item.z - item.footprint / 2);
            }
            EXPECT_NEAR(minX, 5, 0.01f);
            EXPECT_NEAR(minZ, 10, 0.01f);
        }
    }

    TEST(PadAnchorBehind, SitsInFrontOfTheWorld)
    {
        const Layout world = PlacedLayout({MakeEntry("a"), MakeEntry("b")}, {{0, 0}, {4, 0}}, TestFormats());
        const auto [cx, backZ] = PadAnchorBehind(world);
        EXPECT_FLOAT_EQ(cx, world.centerX - world.width / 2);
        EXPECT_FLOAT_EQ(backZ, world.centerZ + world.depth / 2 + Cell);
    }

    TEST(SortEntries, CommandsAnotherComputerSharesComeBeforeTheFolders)
    {
        std::vector<Entry> entries{MakeEntry("Docs", "folder"), MakeEntry("b.txt"), MakeEntry("Build", FormatNames::Command), MakeEntry("Alpha", "folder")};
        SortEntries(entries, TestFormats());
        std::vector<std::string> names;
        for (const Entry& entry : entries)
        {
            names.push_back(entry.name);
        }
        EXPECT_EQ(names, (std::vector<std::string>{"Build", "Alpha", "Docs", "b.txt"}));
    }
}
