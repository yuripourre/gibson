#include "models/BlockModel.h"
#include "models/FolderModel.h"
#include "models/GatewayModel.h"
#include "models/MonolithModel.h"
#include "models/PylonModel.h"

#include <gtest/gtest.h>

namespace Gibson
{
    namespace
    {
        const Tint Grey{0x808080, 0x404040, 0xffffff, 0x000000};

        Shape Build(const FormatModel& model, double size = 0, int children = 0)
        {
            Entry entry;
            entry.size = size;
            entry.childCount = children;
            Shape shape;
            model.Build(entry, shape);
            return shape;
        }
    }

    TEST(Tint, PicksTheThemesColors)
    {
        const FormatColors light = Grey.For(false), dark = Grey.For(true);
        EXPECT_FLOAT_EQ(light.body.x, Hex(0x808080).x);
        EXPECT_FLOAT_EQ(dark.body.x, Hex(0x404040).x);
        EXPECT_FLOAT_EQ(light.accent.x, 1);
        EXPECT_FLOAT_EQ(dark.accent.x, 0);
        // The default accent is the gold of a symlink's tag.
        EXPECT_FLOAT_EQ((Tint{0, 0}.For(true).accent.x), MarkerColor(true).x);
    }

    TEST(BlockModel, BiggerFilesStandTallerButNotToTheSky)
    {
        const BlockModel model{Grey};
        const Shape small = Build(model, 1e3), big = Build(model, 1e9);
        // A dark body, and a lit plate in the format's color on top of it.
        ASSERT_EQ(small.partCount, 2);
        EXPECT_EQ(small.parts[0].style, PartStyle::Casing);
        EXPECT_EQ(small.parts[1].style, PartStyle::Screen);
        EXPECT_FLOAT_EQ(small.parts[1].y, small.parts[0].height);
        EXPECT_LT(small.parts[1].width, small.parts[0].width);
        EXPECT_GT(big.top, small.top);
        EXPECT_LT(big.top, 3 * small.top);
        EXPECT_FLOAT_EQ(Build(model, 0).top, 0.3f);
        EXPECT_FLOAT_EQ(small.footprint, BlockModel::Width);
        // Negative sizes (unknown) count as empty.
        EXPECT_FLOAT_EQ(BlockModel::HeightFor(-5), BlockModel::HeightFor(0));
    }

    TEST(FolderModel, PagesHintAtHowFullItIs)
    {
        const FolderModel model{Grey};
        EXPECT_EQ(Build(model, 0, 0).partCount, 1);
        EXPECT_EQ(Build(model, 0, 1).partCount, 2);
        EXPECT_EQ(Build(model, 0, 8).partCount, 1 + 4);
        EXPECT_EQ(Build(model, 0, 1000).partCount, 1 + FolderModel::MaxPages);
        const Shape full = Build(model, 0, 50);
        EXPECT_EQ(full.parts[1].style, PartStyle::Page);
        EXPECT_GT(full.parts[2].y, full.parts[1].y);
        EXPECT_FLOAT_EQ(full.footprint, FolderModel::Width);
        EXPECT_EQ(FolderModel::PagesFor(2), 2);
        EXPECT_EQ(FolderModel::PagesFor(3), 2);
        EXPECT_EQ(FolderModel::PagesFor(4), 3);
    }

    TEST(PylonModel, StandsOnItsDisc)
    {
        const Shape shape = Build(PylonModel{Grey});
        ASSERT_EQ(shape.partCount, 3);
        EXPECT_EQ(shape.parts[2].style, PartStyle::Accent);
        EXPECT_FLOAT_EQ(shape.footprint, 0.9f);
        EXPECT_GT(shape.top, 1);
    }

    TEST(MonolithModel, IsTallWithAScreenOnTop)
    {
        const Shape shape = Build(MonolithModel{Grey});
        ASSERT_EQ(shape.partCount, 2);
        EXPECT_EQ(shape.parts[1].style, PartStyle::Accent);
        EXPECT_FLOAT_EQ(shape.parts[1].y, shape.parts[0].height);
        EXPECT_GT(shape.top, 1.5f);
    }

    TEST(GatewayModel, PostsStandApartUnderARoof)
    {
        const Shape shape = Build(GatewayModel{Grey});
        ASSERT_EQ(shape.partCount, 4);
        EXPECT_LT(shape.parts[1].dx, 0);
        EXPECT_GT(shape.parts[2].dx, 0);
        EXPECT_EQ(shape.parts[3].style, PartStyle::Accent);
        EXPECT_FLOAT_EQ(shape.footprint, FolderModel::Width);
    }
}
