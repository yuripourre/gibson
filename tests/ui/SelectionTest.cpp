#include "Selection.h"

#include "Entries.h"

#include <gtest/gtest.h>

namespace Gibson
{
    using TestSupport::TestFormats;
    using TestSupport::MakeEntry;

    namespace
    {
        Layout Grid(int count)
        {
            std::vector<Entry> entries;
            for (int i = 0; i < count; ++i)
            {
                entries.push_back(MakeEntry("f" + std::to_string(i)));
            }
            return ComputeLayout(entries, TestFormats());
        }
    }

    TEST(NextSelection, StartsAtTheFirst)
    {
        EXPECT_EQ(NextSelection(Grid(4), -1, 1, 0), 0);
        EXPECT_EQ(NextSelection(Grid(0), -1, 1, 0), -1);
    }

    TEST(NextSelection, StepsAcrossTheGrid)
    {
        const Layout grid = Grid(6);
        ASSERT_EQ(grid.cols, 3);
        EXPECT_EQ(NextSelection(grid, 1, 1, 0), 2);
        EXPECT_EQ(NextSelection(grid, 1, -1, 0), 0);
        EXPECT_EQ(NextSelection(grid, 1, 0, 1), 4);
        EXPECT_EQ(NextSelection(grid, 4, 0, -1), 1);
        // Off the edge, nothing.
        EXPECT_EQ(NextSelection(grid, 4, 0, 1), -1);
        EXPECT_EQ(NextSelection(grid, 0, -1, 0), -1);
    }

    TEST(NextSelection, PicksTheNearestPlacedObjectThatWay)
    {
        const std::vector<Entry> entries{MakeEntry("a"), MakeEntry("b"), MakeEntry("c"), MakeEntry("d")};
        // b straight right, c further right but nearer diagonally, d left.
        const Layout layout = PlacedLayout(entries, {{0, 0}, {4, 0}, {3, 2.5f}, {-3, 0}}, TestFormats());
        EXPECT_EQ(NextSelection(layout, 0, 1, 0), 1);
        EXPECT_EQ(NextSelection(layout, 0, -1, 0), 3);
        EXPECT_EQ(NextSelection(layout, 0, 0, 1), 2);
        EXPECT_EQ(NextSelection(layout, 0, 0, -1), -1);
    }
}
