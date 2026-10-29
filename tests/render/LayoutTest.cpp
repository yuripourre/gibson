#include "Layout.h"

#include "Entries.h"

#include <gtest/gtest.h>

namespace Gibson
{
    using TestSupport::MakeEntry;

    TEST(SortEntries, PutsFoldersFirstThenByName)
    {
        std::vector<Entry> entries{MakeEntry("b.txt"), MakeEntry("Zeta", Kind::Folder), MakeEntry("a.txt"), MakeEntry("Alpha", Kind::Folder)};
        SortEntries(entries);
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
        const Layout layout = ComputeLayout(entries);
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
        const Layout layout = ComputeLayout(entries);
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
        EXPECT_GT(ComputeLayout(tall).depth, ComputeLayout(flat).depth);
    }

    TEST(ComputeLayout, BiggerFilesAreTaller)
    {
        const Layout layout = ComputeLayout({MakeEntry("small", Kind::Other, 1000), MakeEntry("big", Kind::Other, 1e9)});
        EXPECT_GT(layout.items[1].top, layout.items[0].top);
    }

    TEST(ComputeLayout, FoldersGetPagesForTheirContents)
    {
        const Layout layout = ComputeLayout({MakeEntry("empty", Kind::Folder, 0, 0), MakeEntry("full", Kind::Folder, 0, 50)});
        EXPECT_EQ(layout.items[0].partCount, 1);
        EXPECT_GT(layout.items[1].partCount, 1);
    }

    TEST(ComputeLayout, TheParentDoorIsAGateway)
    {
        Entry door = MakeEntry("↑ Home", Kind::Folder);
        door.parentDoor = true;
        const Layout layout = ComputeLayout({door});
        const Item& item = layout.items[0];
        EXPECT_EQ(item.partCount, 4);
        // Posts on both sides, taller than a folder.
        EXPECT_LT(item.parts[1].dx, 0);
        EXPECT_GT(item.parts[2].dx, 0);
        EXPECT_GT(item.top, 1);
    }

    TEST(PlacedLayout, StandsItemsWhereTheyWerePut)
    {
        const Layout layout = PlacedLayout({MakeEntry("a"), MakeEntry("b")}, {{-3, 1}, {5, -2}});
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
        const Layout layout = PlacedLayout({}, {});
        EXPECT_FLOAT_EQ(layout.centerX, 0);
        EXPECT_FLOAT_EQ(layout.centerZ, 0);
        EXPECT_FLOAT_EQ(layout.width, Cell);
    }
}
