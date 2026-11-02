#include "Thumbs.h"

#include <gtest/gtest.h>

#include <vector>

namespace Gibson
{
    namespace
    {
        // A BGRA buffer of one color.
        std::vector<uint8_t> Filled(int width, int height, uint8_t b, uint8_t g, uint8_t r, uint8_t a)
        {
            std::vector<uint8_t> pixels(static_cast<size_t>(width) * height * 4);
            for (size_t i = 0; i < pixels.size(); i += 4)
            {
                pixels[i] = b;
                pixels[i + 1] = g;
                pixels[i + 2] = r;
                pixels[i + 3] = a;
            }
            return pixels;
        }
    }

    TEST(ScaleWindowFrame, TurnsBgraIntoRgba)
    {
        const std::vector<uint8_t> pixels = Filled(2, 2, 10, 20, 30, 40);
        const auto image = ScaleWindowFrame(pixels.data(), pixels.size(), 8, 2, 2, {0, 0, 2, 2}, true);
        ASSERT_TRUE(image);
        EXPECT_EQ(image->width, 2);
        EXPECT_EQ(image->height, 2);
        EXPECT_EQ(image->rgba[0], 30);
        EXPECT_EQ(image->rgba[1], 20);
        EXPECT_EQ(image->rgba[2], 10);
        EXPECT_EQ(image->rgba[3], 40);
    }

    TEST(ScaleWindowFrame, ANoAlphaFormatIsOpaque)
    {
        const std::vector<uint8_t> pixels = Filled(1, 1, 1, 2, 3, 0);
        const auto image = ScaleWindowFrame(pixels.data(), pixels.size(), 4, 1, 1, {0, 0, 1, 1}, false);
        ASSERT_TRUE(image);
        EXPECT_EQ(image->rgba[3], 255);
    }

    // Mutter sends a monitor-sized buffer with the window in part of it.
    TEST(ScaleWindowFrame, KeepsOnlyTheCrop)
    {
        std::vector<uint8_t> pixels = Filled(4, 4, 0, 0, 0, 255);
        pixels[(2 * 4 + 3) * 4 + 2] = 200;
        const auto image = ScaleWindowFrame(pixels.data(), pixels.size(), 16, 4, 4, {3, 2, 1, 1}, true);
        ASSERT_TRUE(image);
        EXPECT_EQ(image->width, 1);
        EXPECT_EQ(image->height, 1);
        EXPECT_EQ(image->rgba[0], 200);
    }

    TEST(ScaleWindowFrame, ReadsRowsByTheirStride)
    {
        // Two pixels wide with two pixels of padding on every row.
        std::vector<uint8_t> pixels(4 * 2 * 4);
        pixels[16 + 2] = 99;
        const auto image = ScaleWindowFrame(pixels.data(), pixels.size(), 16, 2, 2, {0, 1, 1, 1}, true);
        ASSERT_TRUE(image);
        EXPECT_EQ(image->rgba[0], 99);
    }

    TEST(ScaleWindowFrame, AveragesDownToTheLimitByAWholeFactor)
    {
        std::vector<uint8_t> pixels = Filled(1920, 1160, 0, 0, 0, 255);
        // One block of four pixels across and down at the start, half of it lit.
        for (int y = 0; y < 4; ++y)
        {
            for (int x = 0; x < 2; ++x)
            {
                pixels[(static_cast<size_t>(y) * 1920 + x) * 4 + 2] = 200;
            }
        }
        const auto image = ScaleWindowFrame(pixels.data(), pixels.size(), 1920 * 4, 1920, 1160, {0, 0, 1920, 1160}, true);
        ASSERT_TRUE(image);
        EXPECT_EQ(image->width, 480);
        EXPECT_EQ(image->height, 290);
        EXPECT_EQ(image->rgba.size(), 480u * 290u * 4u);
        EXPECT_EQ(image->rgba[0], 100);
        EXPECT_EQ(image->rgba[4], 0);
    }

    TEST(ScaleWindowFrame, AThinWindowStaysAtLeastOnePixel)
    {
        const std::vector<uint8_t> pixels = Filled(2000, 3, 9, 9, 9, 255);
        const auto image = ScaleWindowFrame(pixels.data(), pixels.size(), 2000 * 4, 2000, 3, {0, 0, 2000, 3}, true);
        ASSERT_TRUE(image);
        EXPECT_EQ(image->height, 1);
        EXPECT_EQ(image->rgba[0], 9);
    }

    TEST(ScaleWindowFrame, RefusesWhatDoesNotFit)
    {
        const std::vector<uint8_t> pixels = Filled(4, 4, 1, 1, 1, 1);
        const size_t size = pixels.size();
        EXPECT_FALSE(ScaleWindowFrame(nullptr, size, 16, 4, 4, {0, 0, 4, 4}, true));
        EXPECT_FALSE(ScaleWindowFrame(pixels.data(), size, 16, 4, 4, {2, 0, 3, 1}, true));
        EXPECT_FALSE(ScaleWindowFrame(pixels.data(), size, 16, 4, 4, {0, 3, 1, 2}, true));
        EXPECT_FALSE(ScaleWindowFrame(pixels.data(), size, 16, 4, 4, {-1, 0, 1, 1}, true));
        EXPECT_FALSE(ScaleWindowFrame(pixels.data(), size, 16, 4, 4, {0, 0, 0, 1}, true));
        // A row shorter than the width, and a buffer shorter than the crop.
        EXPECT_FALSE(ScaleWindowFrame(pixels.data(), size, 8, 4, 4, {0, 0, 4, 4}, true));
        EXPECT_FALSE(ScaleWindowFrame(pixels.data(), size - 1, 16, 4, 4, {0, 0, 4, 4}, true));
    }
}
