#include "FillTrend.h"

#include <gtest/gtest.h>

namespace Gibson
{
    TEST(FillTrend, TellsWhenAFillingDiskWillBeFull)
    {
        constexpr int64_t Minute = 60'000'000;
        FillTrend trend;
        trend.Add(0, 100);
        // Under 15 minutes of history: no guess yet.
        EXPECT_DOUBLE_EQ(trend.FullIn(10 * Minute, 110, 1000), 0);
        // Readings closer than 5 minutes apart are not kept.
        trend.Add(2 * Minute, 500);
        // 10 per minute over 20 minutes, with 800 left: 80 minutes.
        EXPECT_DOUBLE_EQ(trend.FullIn(20 * Minute, 300, 1100), 80 * 60);
        // Flat or shrinking: not filling.
        EXPECT_DOUBLE_EQ(trend.FullIn(30 * Minute, 100, 1000), 0);
        EXPECT_DOUBLE_EQ(trend.FullIn(30 * Minute, 90, 1000), 0);
        // A month away or more does not count.
        EXPECT_DOUBLE_EQ(trend.FullIn(60 * Minute, 101, 1e9), 0);
    }

    TEST(FillTrend, KeepsTheLastHour)
    {
        constexpr int64_t Minute = 60'000'000;
        FillTrend trend;
        for (int i = 0; i <= 24; ++i)
        {
            trend.Add(i * 5 * Minute, i < 12 ? 0 : 100);
        }
        // The flat first hour is forgotten: from 60 min (100) to 120 min (100).
        EXPECT_DOUBLE_EQ(trend.FullIn(120 * Minute, 100, 1000), 0);
        // From 60 min at 100 to 120 min at 160: 1 per minute, 840 to go.
        EXPECT_DOUBLE_EQ(trend.FullIn(120 * Minute, 160, 1000), 840 * 60);
    }
}
