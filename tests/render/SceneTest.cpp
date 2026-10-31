#include "Scene.h"

#include "Entries.h"

#include <gtest/gtest.h>

namespace Gibson
{
    using TestSupport::TestFormats;
    using TestSupport::MakeEntry;

    namespace
    {
        // Straight down onto (x, z).
        Ray Down(float x, float z)
        {
            return {{x, 20, z}, {0, -1, 0}};
        }

        std::vector<Entry> ThreeFiles()
        {
            return {MakeEntry("a.txt"), MakeEntry("b.txt"), MakeEntry("c.txt")};
        }

        // Atlas rects for the scene's text: a label per entry, then the crumbs
        // and the separator, each 100 by 20 pixels.
        TextImage FakeText(size_t labels, size_t crumbs)
        {
            TextImage image;
            image.width = 1000;
            image.height = 1000;
            for (size_t i = 0; i < labels + crumbs + 1; ++i)
            {
                image.rects.push_back({0, static_cast<int>(i) * 20, 100, 20});
            }
            return image;
        }
    }

    TEST(Scene, ARowOfTheGridIsOneRange)
    {
        std::vector<Entry> entries;
        for (int i = 0; i < 20; ++i)
        {
            entries.push_back(MakeEntry("f" + std::to_string(i) + ".txt"));
        }
        Scene scene{TestFormats()};
        scene.SetEntries(entries, {}, false);
        const Layout& layout = scene.GetLayout();
        ASSERT_EQ(scene.Ranges().size(), static_cast<size_t>(layout.rows));
        // Together they cover every block, in order, and each holds its row.
        uint32_t next = 0;
        for (const InstanceRange& range : scene.Ranges())
        {
            EXPECT_EQ(range.first, next);
            next += range.count;
        }
        for (const Item& item : layout.items)
        {
            const InstanceRange& range = scene.Ranges()[item.row];
            EXPECT_LE(range.min.x, item.x - item.footprint / 2);
            EXPECT_GE(range.max.x, item.x + item.footprint / 2);
            EXPECT_GE(range.max.y, item.top);
            EXPECT_LE(range.min.z, item.z);
            EXPECT_GE(range.max.z, item.z);
        }
    }

    TEST(Scene, AMovedEntryTakesItsRangeAlong)
    {
        const std::vector<Entry> entries = ThreeFiles();
        const Layout placed = PlacedLayout(entries, {{0, 0}, {3, 0}, {6, 0}}, TestFormats());
        Scene scene{TestFormats()};
        scene.SetEntries(entries, {}, false, &placed);
        ASSERT_EQ(scene.Ranges().size(), 3u);
        GlRenderer sink;
        scene.MoveEntry(1, 20, -5, sink);
        EXPECT_LT(scene.Ranges()[1].min.x, 20);
        EXPECT_GT(scene.Ranges()[1].max.x, 20);
        EXPECT_LT(scene.Ranges()[1].min.z, -5);
        EXPECT_GT(scene.Ranges()[0].max.x, 0);
        EXPECT_LT(scene.Ranges()[0].max.x, 3);
    }

    TEST(Scene, FindsEntriesByUri)
    {
        Scene scene{TestFormats()};
        scene.SetEntries(ThreeFiles(), {}, false);
        EXPECT_EQ(scene.IndexOf("file:///test/b.txt"), 1);
        EXPECT_EQ(scene.IndexOf("file:///test/missing"), -1);
    }

    TEST(Scene, PicksTheBlockUnderTheRay)
    {
        Scene scene{TestFormats()};
        scene.SetEntries(ThreeFiles(), {}, false);
        const Item& item = scene.GetLayout().items[2];
        EXPECT_EQ(scene.PickEntry(Down(item.x, item.z)), 2);
        EXPECT_EQ(scene.PickEntry(Down(item.x + 50, item.z)), -1);
    }

    TEST(Scene, AppearingEntriesCannotBePickedYet)
    {
        Scene scene{TestFormats()};
        scene.SetEntries(ThreeFiles(), {}, true);
        const Item& item = scene.GetLayout().items[0];
        EXPECT_EQ(scene.PickEntry(Down(item.x, item.z)), -1);
    }

    TEST(Scene, PicksTheFloor)
    {
        Scene scene{TestFormats()};
        const auto hit = scene.PickFloor({{1, 10, 1}, Normalize({1, -1, 0})});
        ASSERT_TRUE(hit.has_value());
        EXPECT_NEAR(hit->x, 11, 1e-4f);
        EXPECT_NEAR(hit->y, 0, 1e-4f);
        EXPECT_FALSE(scene.PickFloor({{0, 10, 0}, {0, 1, 0}}).has_value());
    }

    TEST(Scene, HighlightTracksHoverAndSelection)
    {
        Scene scene{TestFormats()};
        scene.SetEntries(ThreeFiles(), {}, false);
        scene.SetHighlight(1, 2);
        EXPECT_EQ(scene.Hovered(), 1);
        EXPECT_EQ(scene.Selected(), 2);
        // New entries clear both.
        scene.SetEntries(ThreeFiles(), {}, false);
        EXPECT_EQ(scene.Hovered(), -1);
        EXPECT_EQ(scene.Selected(), -1);
    }

    TEST(Scene, AnchorIsTheTopOfTheBlock)
    {
        Scene scene{TestFormats()};
        scene.SetEntries(ThreeFiles(), {}, false);
        const Item& item = scene.GetLayout().items[1];
        const Vec3 anchor = scene.Anchor(1);
        EXPECT_FLOAT_EQ(anchor.x, item.x);
        EXPECT_FLOAT_EQ(anchor.y, item.top);
        EXPECT_FLOAT_EQ(anchor.z, item.z);
    }

    TEST(Scene, TextRequestsListLabelsThenCrumbs)
    {
        Scene scene{TestFormats()};
        scene.SetEntries(ThreeFiles(), {}, false);
        const auto requests = scene.TextRequests({"World", "Home"}, "empty");
        ASSERT_EQ(requests.size(), 3u + 2 + 1);
        EXPECT_EQ(requests[0].text, "a.txt");
        EXPECT_EQ(requests[3].text, "World");
        // The current folder is the heading.
        EXPECT_FALSE(requests[3].bold);
        EXPECT_TRUE(requests[4].bold);
    }

    TEST(Scene, AnEmptyFolderShowsItsNote)
    {
        Scene scene{TestFormats()};
        scene.SetEntries({}, {}, false);
        const auto requests = scene.TextRequests({"World"}, "Nothing here");
        EXPECT_EQ(requests[0].text, "Nothing here");
    }

    TEST(Scene, PicksBreadcrumbSegments)
    {
        Scene scene{TestFormats()};
        GlRenderer renderer;
        scene.SetEntries(ThreeFiles(), {}, false);
        scene.SetTextRects(FakeText(3, 2), 2, renderer);
        // The crumbs run along the front edge, left to right from the grid's left.
        const Layout& layout = scene.GetLayout();
        const float z = layout.centerZ + layout.depth / 2 + 0.9f;
        const float left = layout.centerX - layout.width / 2 + 0.2f;
        // Each crumb is 0.5 high and 5 times as wide; the separator sits between them.
        constexpr float CrumbWidth = 2.5f;
        constexpr float CrumbHalfHeight = 0.25f;
        const float y = CrumbHalfHeight + BillboardLift;
        auto Aim = [&](float x) {
            const Vec3 at{x, y, z};
            return Ray{{x, y + 1.5f, z + 4}, Normalize(at - Vec3{x, y + 1.5f, z + 4})};
        };
        EXPECT_EQ(scene.PickCrumb(Aim(left + CrumbWidth / 2)), 0);
        EXPECT_EQ(scene.PickCrumb(Aim(left + CrumbWidth * 2 + CrumbWidth / 2)), 1);
        EXPECT_EQ(scene.PickCrumb(Aim(left + CrumbWidth / 2 + 40)), -1);
    }

    TEST(Scene, ThumbnailRequestsComeFromEntriesWithImages)
    {
        auto entries = ThreeFiles();
        entries[1].thumb = "/tmp/b.png";
        Scene scene{TestFormats()};
        scene.SetEntries(entries, {}, false);
        const auto requests = scene.ThumbRequests();
        ASSERT_EQ(requests.size(), 1u);
        EXPECT_EQ(requests[0].entry, 1);
        EXPECT_EQ(requests[0].path, "/tmp/b.png");
    }

    TEST(Scene, MovingAnEntryMovesItsBlock)
    {
        Scene scene{TestFormats()};
        GlRenderer renderer;
        scene.SetEntries(ThreeFiles(), {}, false);
        scene.Upload(renderer);
        scene.MoveEntry(0, 30, -4, renderer);
        EXPECT_EQ(scene.PickEntry(Down(30, -4)), 0);
    }

    TEST(AppearingUris, ListsWhatIsNew)
    {
        const auto appearing = AppearingUris({MakeEntry("a"), MakeEntry("b")}, {MakeEntry("b"), MakeEntry("c")});
        EXPECT_EQ(appearing, (std::set<std::string>{"file:///test/c"}));
    }
}
