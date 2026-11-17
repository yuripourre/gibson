#include "scene/BlockWriter.h"
#include "scene/CullRanges.h"
#include "scene/EntryAnimations.h"
#include "scene/SceneLabels.h"
#include "scene/ScenePicker.h"
#include "scene/Shadows.h"
#include "scene/ThumbQuads.h"

#include "Entries.h"
#include "FormatNames.h"

#include <gtest/gtest.h>

namespace Gibson
{
    using TestSupport::MakeEntry;
    using TestSupport::TestFormats;

    namespace
    {
        Layout TwoInARow()
        {
            return PlacedLayout({MakeEntry("a"), MakeEntry("b", "folder", 0, 8)}, {{0, 0}, {4, 0}}, TestFormats());
        }

        EntryAnimations Resting(size_t count)
        {
            EntryAnimations anims;
            anims.Reset(count);
            return anims;
        }
    }

    TEST(EntryAnimations, HoverLiftsAndSelectionLiftsMore)
    {
        EntryAnimations anims = Resting(3);
        anims.SetHighlight(0, 1);
        EXPECT_FLOAT_EQ(anims[0].liftTarget, EntryAnimations::HoverLift);
        EXPECT_FLOAT_EQ(anims[1].liftTarget, EntryAnimations::SelectLift);
        EXPECT_FLOAT_EQ(anims[2].liftTarget, 0);
        // Moving the hover lets the old one down.
        anims.SetHighlight(2, 1);
        EXPECT_FLOAT_EQ(anims[0].liftTarget, 0);
        EXPECT_EQ(anims.Hovered(), 2);
    }

    TEST(EntryAnimations, EasesUntilSettledThenStops)
    {
        EntryAnimations anims = Resting(2);
        anims.SetHighlight(-1, 1);
        EXPECT_EQ(anims.Step(0.016f), (std::vector<size_t>{1}));
        EXPECT_GT(anims[1].lift, 0);
        EXPECT_LT(anims[1].lift, EntryAnimations::SelectLift);
        for (int i = 0; i < 200 && !anims.Step(0.016f).empty(); ++i)
        {
        }
        EXPECT_FLOAT_EQ(anims[1].lift, EntryAnimations::SelectLift);
        EXPECT_TRUE(anims.Step(0.016f).empty());
    }

    TEST(EntryAnimations, NewEntriesGrowInWithAnOvershoot)
    {
        EntryAnimations anims = Resting(1);
        anims.Appear(0);
        EXPECT_NEAR(anims.Grown(0), 0, 1e-6f);
        float most = 0;
        for (int i = 0; i < 200 && !anims.Step(0.016f).empty(); ++i)
        {
            most = std::max(most, anims.Grown(0));
        }
        EXPECT_GT(most, 1);
        EXPECT_FLOAT_EQ(anims.Grown(0), 1);
    }

    TEST(BlockWriter, PaintsPartsInTheFormatsColors)
    {
        const Layout layout = TwoInARow();
        const EntryAnimations anims = Resting(2);
        const Entry folder = MakeEntry("b", "folder", 0, 8);
        std::vector<BlockInstance> blocks(static_cast<size_t>(layout.items[1].partCount));
        BlockWriter{TestFormats()}.Write(layout.items[1], folder, anims[1], true, blocks.data());
        const Vec3 body = TestFormats().Of(folder).model->Colors(true).body;
        // The base is the theme's dark casing; the pages carry the format's color, lightened.
        EXPECT_FLOAT_EQ(blocks[0].color[0], PaletteFor(true).casing.x);
        EXPECT_FLOAT_EQ(blocks[0].position[0], 4);
        EXPECT_GT(blocks[1].color[0], body.x);
        EXPECT_FLOAT_EQ(blocks[1].emissive, 0);
    }

    TEST(BlockWriter, AFilesColorIsInTheLitPlateOnItsCasing)
    {
        const Layout layout = TwoInARow();
        const EntryAnimations anims = Resting(2);
        Entry file = MakeEntry("a");
        std::vector<BlockInstance> blocks(static_cast<size_t>(layout.items[0].partCount));
        BlockWriter writer{TestFormats()};
        writer.Write(layout.items[0], file, anims[0], true, blocks.data());
        ASSERT_EQ(blocks.size(), 2u);
        const Vec3 body = TestFormats().Of(file).model->Colors(true).body;
        EXPECT_FLOAT_EQ(blocks[0].color[0], PaletteFor(true).casing.x);
        EXPECT_FLOAT_EQ(blocks[0].emissive, 0);
        EXPECT_FLOAT_EQ(blocks[1].color[0], body.x);
        EXPECT_GT(blocks[1].emissive, 0);
        // A missing file's plate goes out.
        file.missing = true;
        writer.Write(layout.items[0], file, anims[0], true, blocks.data());
        EXPECT_FLOAT_EQ(blocks[1].emissive, 0);
    }

    TEST(BlockWriter, MissingFilesFadeAndLiftedOnesRise)
    {
        const Layout layout = TwoInARow();
        Entry entry = MakeEntry("a");
        // One instance per part of the entry's model.
        const auto parts = static_cast<size_t>(layout.items[0].partCount);
        std::vector<BlockInstance> normal(parts), missing(parts), lifted(parts);
        EntryAnimations::Anim rest;
        BlockWriter writer{TestFormats()};
        writer.Write(layout.items[0], entry, rest, true, normal.data());
        entry.missing = true;
        writer.Write(layout.items[0], entry, rest, true, missing.data());
        EXPECT_NE(normal[0].color[0], missing[0].color[0]);
        entry.missing = false;
        EntryAnimations::Anim up;
        up.lift = 0.1f;
        writer.Write(layout.items[0], entry, up, true, lifted.data());
        EXPECT_FLOAT_EQ(lifted[0].position[1], normal[0].position[1] + 0.1f);
    }

    TEST(BuildShadows, OneUnderEachGrownEntryLongerWhenTaller)
    {
        const Layout layout = TwoInARow();
        EntryAnimations anims = Resting(2);
        const auto shadows = BuildShadows(layout, anims);
        ASSERT_EQ(shadows.size(), 2u);
        // The folder's pages make it taller than the empty file: a softer shadow.
        EXPECT_GT(shadows[1].blur, shadows[0].blur);
        anims.Appear(0);
        EXPECT_EQ(BuildShadows(layout, anims).size(), 1u);
    }

    TEST(BuildThumbQuads, KeepsThePicturesAspectOnTop)
    {
        const Layout layout = TwoInARow();
        const auto quads = BuildThumbQuads(layout, Resting(2), {{0, 0, 0, 1, 1, 2.0f}});
        ASSERT_EQ(quads.size(), 1u);
        // Twice as wide as tall, above the block.
        EXPECT_FLOAT_EQ(quads[0].axisU[0], 2 * quads[0].axisV[1]);
        EXPECT_GT(quads[0].center[1], layout.items[0].top);
        EXPECT_FLOAT_EQ(quads[0].billboard, BillboardQuad);
    }

    TEST(BuildThumbQuads, CommandsWearBillboardsOnTheScreen)
    {
        Entry command = MakeEntry("firefox", FormatNames::Command);
        const Layout layout = PlacedLayout({command}, {{0, 0}}, TestFormats());
        const auto quads = BuildThumbQuads(layout, Resting(1), {{0, 0, 0, 1, 1, 1.0f}});
        ASSERT_EQ(quads.size(), 1u);
        EXPECT_FLOAT_EQ(quads[0].billboard, BillboardQuad);
        EXPECT_FLOAT_EQ(quads[0].axisV[1], quads[0].axisU[0]);
        EXPECT_GT(quads[0].center[1], layout.items[0].top);
    }

    TEST(SceneLabels, AsksForEachNameThenTheCrumbs)
    {
        const auto requests = SceneLabels::Requests({MakeEntry("a"), MakeEntry("b")}, {"World", "Home"}, "empty");
        ASSERT_EQ(requests.size(), 5u);
        EXPECT_EQ(requests[0].text, "a");
        EXPECT_FALSE(requests[2].bold);
        EXPECT_TRUE(requests[3].bold);
        EXPECT_EQ(SceneLabels::Requests({}, {"World"}, "empty")[0].text, "empty");
    }

    TEST(SceneLabels, LaysOutTheBreadcrumbOnceTheAtlasMatches)
    {
        const Layout layout = TwoInARow();
        SceneLabels labels;
        EXPECT_TRUE(labels.Build(layout, 2, true).empty());
        TextImage image;
        image.width = image.height = 100;
        for (int i = 0; i < 2 + 2 + 1; ++i)
        {
            image.rects.push_back({0, i * 10, 40, 10});
        }
        labels.SetAtlas(image, 2);
        // Two labels, two crumbs and a separator between them.
        EXPECT_EQ(labels.Build(layout, 2, true).size(), 5u);
        ASSERT_EQ(labels.Crumbs().segments.size(), 2u);
        EXPECT_LT(labels.Crumbs().segments[0].second, labels.Crumbs().segments[1].first);
        EXPECT_GT(labels.Crumbs().z, layout.centerZ);
    }

    TEST(ScenePicker, PicksBlocksFloorAndCrumbs)
    {
        const Layout layout = TwoInARow();
        EntryAnimations anims = Resting(2);
        EXPECT_EQ(PickEntry(layout, anims, {{4, 10, 0}, {0, -1, 0}}), 1);
        EXPECT_EQ(PickEntry(layout, anims, {{2, 10, 0}, {0, -1, 0}}), -1);
        anims.Appear(1);
        EXPECT_EQ(PickEntry(layout, anims, {{4, 10, 0}, {0, -1, 0}}), -1);
        const auto floor = PickFloor({{1, 2, 3}, Normalize({0, -1, 1})});
        ASSERT_TRUE(floor);
        EXPECT_NEAR(floor->z, 5, 1e-4f);
        EXPECT_FALSE(PickFloor({{0, 1, 0}, {0, 1, 0}}));
        const CrumbBar crumbs{{{0, 1}, {2, 3}}, 5, 0.25f};
        const float y = 0.25f + BillboardLift;
        const Vec3 second{2.5f, y, 5};
        auto Aim = [](Vec3 at, Vec3 eye) { return Ray{eye, Normalize(at - eye)}; };
        EXPECT_EQ(PickCrumb(crumbs, Aim(second, {2.5f, y + 2, 8})), 1);
        // From the side the quad turns to face the ray.
        EXPECT_EQ(PickCrumb(crumbs, Aim(second, {6, y, 5})), 1);
        // Straight down onto the center: the quad lies flat and still hits.
        EXPECT_EQ(PickCrumb(crumbs, Aim(second, {2.5f, 10, 5})), 1);
        EXPECT_EQ(PickCrumb(crumbs, Aim({1.5f, y, 5}, {1.5f, y + 2, 8})), -1);
        EXPECT_EQ(PickCrumb(crumbs, Aim({2.5f, y + 2, 5}, {2.5f, y + 2, 8})), -1);
        EXPECT_FLOAT_EQ(AnchorOf(layout, anims, 0).y, layout.items[0].top);
    }

    TEST(CullRanges, OnePerPlacedEntryAndOnePerGridRow)
    {
        const Layout placed = TwoInARow();
        const CullRanges each = BuildCullRanges(placed, {0, placed.items[0].partCount});
        ASSERT_EQ(each.ranges.size(), 2u);
        EXPECT_EQ(each.rangeOf, (std::vector<int>{0, 1}));
        EXPECT_LT(each.ranges[0].min.x, 0);
        EXPECT_GT(each.ranges[1].max.y, placed.items[1].top);

        std::vector<Entry> entries;
        for (int i = 0; i < 9; ++i)
        {
            entries.push_back(MakeEntry("f" + std::to_string(i)));
        }
        const Layout grid = ComputeLayout(entries, TestFormats());
        std::vector<int> first;
        int next = 0;
        for (int i = 0; i < 9; ++i)
        {
            first.push_back(next);
            next += grid.items[static_cast<size_t>(i)].partCount;
        }
        const CullRanges rows = BuildCullRanges(grid, first);
        EXPECT_EQ(rows.ranges.size(), static_cast<size_t>(grid.rows));
        EXPECT_EQ(rows.ranges[0].count, static_cast<uint32_t>(grid.cols * grid.items[0].partCount));
    }
}
