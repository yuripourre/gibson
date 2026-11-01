#include "Theme.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>

namespace Gibson
{
    namespace
    {
        float Linear(float channel)
        {
            return channel <= 0.03928f ? channel / 12.92f : std::pow((channel + 0.055f) / 1.055f, 2.4f);
        }

        float Luminance(Vec3 color)
        {
            return 0.2126f * Linear(color.x) + 0.7152f * Linear(color.y) + 0.0722f * Linear(color.z);
        }

        float Contrast(Vec3 a, Vec3 b)
        {
            const float la = Luminance(a), lb = Luminance(b);
            return (std::max(la, lb) + 0.05f) / (std::min(la, lb) + 0.05f);
        }

        class ThemeText : public ::testing::TestWithParam<bool>
        {
        };
    }

    TEST_P(ThemeText, SignalsReadOnTheFloor)
    {
        const Vec3 floor = PaletteFor(GetParam()).floor;
        const TextColors& text = TextColorsFor(GetParam());
        for (Vec3 color : {text.alert, text.warn, text.ok, text.down, text.up})
        {
            EXPECT_GE(Contrast(color, floor), 4.0f);
        }
    }

    TEST_P(ThemeText, PortNumbersReadOnTheirPlates)
    {
        const Vec3 stone = SignalsFor(GetParam()).stone;
        const TextColors& text = TextColorsFor(GetParam());
        EXPECT_GE(Contrast(text.warn, stone), 3.0f);
        EXPECT_GE(Contrast(text.ok, stone), 3.0f);
    }

    TEST_P(ThemeText, QuietTextStillReads)
    {
        const Palette& palette = PaletteFor(GetParam());
        EXPECT_GE(Contrast(palette.subtext, palette.floor), 4.0f);
        EXPECT_GE(Contrast(TextColorsFor(GetParam()).muted, palette.floor), 3.0f);
    }

    INSTANTIATE_TEST_SUITE_P(BothThemes, ThemeText, ::testing::Bool());
}
