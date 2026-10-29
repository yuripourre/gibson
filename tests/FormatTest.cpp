#include "Format.h"

#include <gtest/gtest.h>

namespace Gibson
{
    TEST(FormatSize, UsesDecimalUnits)
    {
        EXPECT_EQ(FormatSize(0), "0 bytes");
        EXPECT_EQ(FormatSize(999), "999 bytes");
        EXPECT_EQ(FormatSize(1000), "1.0 kB");
        EXPECT_EQ(FormatSize(12345), "12 kB");
        EXPECT_EQ(FormatSize(3.4e9), "3.4 GB");
        EXPECT_EQ(FormatSize(2e15), "2000 TB");
    }

    TEST(FormatRate, IsASizePerSecond)
    {
        EXPECT_EQ(FormatRate(1500), "1.5 kB/s");
    }

    TEST(FormatDuration, ShowsTheLargestUnits)
    {
        EXPECT_EQ(FormatDuration(45.9), "45s");
        EXPECT_EQ(FormatDuration(125), "2m");
        EXPECT_EQ(FormatDuration(3 * 3600 + 5 * 60 + 9), "3h 5m");
    }
}
