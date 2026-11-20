#include "GlRenderer.h"

#include <gtest/gtest.h>

namespace Gibson
{
    using Pending = StagedInstances<int>::Pending;

    TEST(StagedInstances, StartsWithNothingToSend)
    {
        StagedInstances<int> staged;
        EXPECT_EQ(staged.Take().what, Pending::What::Nothing);
        EXPECT_EQ(staged.Drawn(), 0u);
    }

    TEST(StagedInstances, SendsEverythingAfterSet)
    {
        StagedInstances<int> staged;
        staged.Set({1, 2, 3});
        const Pending pending = staged.Take();
        EXPECT_EQ(pending.what, Pending::What::All);
        EXPECT_EQ(pending.count, 3u);
        EXPECT_EQ(staged.Drawn(), 3u);
        // Once sent, nothing is pending.
        EXPECT_EQ(staged.Take().what, Pending::What::Nothing);
    }

    TEST(StagedInstances, SendsOnlyTheRangeUpdatesTouched)
    {
        StagedInstances<int> staged;
        staged.Set({0, 0, 0, 0, 0, 0});
        staged.Take();
        staged.Update(4, 7);
        staged.Update(2, 9);
        const Pending pending = staged.Take();
        EXPECT_EQ(pending.what, Pending::What::Range);
        EXPECT_EQ(pending.first, 2u);
        EXPECT_EQ(pending.count, 3u);
        EXPECT_EQ(staged.Items()[4], 7);
        EXPECT_EQ(staged.Drawn(), 6u);
    }

    TEST(StagedInstances, IgnoresUpdatesPastTheEnd)
    {
        StagedInstances<int> staged;
        // Spare capacity keeps the unchecked write of the past harmless here.
        std::vector<int> items{1, 2};
        items.reserve(16);
        staged.Set(std::move(items));
        staged.Take();
        staged.Update(10, 7);
        EXPECT_EQ(staged.Take().what, Pending::What::Nothing);
        EXPECT_EQ(staged.Items().size(), 2u);
    }

    TEST(StagedInstances, SetWinsOverUpdates)
    {
        StagedInstances<int> staged;
        staged.Set({0, 0});
        staged.Take();
        staged.Update(1, 5);
        staged.Set({1, 2, 3, 4});
        EXPECT_EQ(staged.Take().what, Pending::What::All);
        EXPECT_EQ(staged.Drawn(), 4u);
    }

    TEST(StagedInstances, SettingTheSameInstancesSendsNothing)
    {
        StagedInstances<int> staged;
        staged.Set({1, 2, 3});
        staged.Take();
        staged.Set({1, 2, 3});
        EXPECT_EQ(staged.Take().what, Pending::What::Nothing);
        EXPECT_EQ(staged.Drawn(), 3u);
        staged.Set({1, 2, 4});
        EXPECT_EQ(staged.Take().what, Pending::What::All);
        // A new context still gets them again.
        staged.Invalidate();
        staged.Set({1, 2, 4});
        EXPECT_EQ(staged.Take().what, Pending::What::All);
    }

    TEST(StagedInstances, InvalidateSendsEverythingAgain)
    {
        StagedInstances<int> staged;
        staged.Set({1, 2});
        staged.Take();
        staged.Invalidate();
        EXPECT_EQ(staged.Take().what, Pending::What::All);
    }

    TEST(FlipToRgb24, FlipsRowsAndPacksPixels)
    {
        // 2x2 RGBA, bottom row first as GL reads it.
        const uint8_t rgba[] = {
            1, 2, 3, 255, 4, 5, 6, 255,     // bottom
            7, 8, 9, 255, 10, 11, 12, 255,  // top
        };
        // Padded rows, as cairo's stride may be wider than the image.
        constexpr int stride = 12;
        uint8_t out[stride * 2] = {};
        FlipToRgb24(rgba, 2, 2, out, stride);
        const auto pixel = [&](int x, int y) { return reinterpret_cast<const uint32_t*>(out + y * stride)[x]; };
        EXPECT_EQ(pixel(0, 0), 0x070809u);
        EXPECT_EQ(pixel(1, 0), 0x0A0B0Cu);
        EXPECT_EQ(pixel(0, 1), 0x010203u);
        EXPECT_EQ(pixel(1, 1), 0x040506u);
    }
}
