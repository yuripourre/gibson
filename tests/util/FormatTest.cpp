#include "Format.h"

#include <glib.h>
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

    TEST(Percent, RoundsToWholePercent)
    {
        EXPECT_EQ(Percent(0), "0%");
        EXPECT_EQ(Percent(0.426), "43%");
        EXPECT_EQ(Percent(1), "100%");
    }

    TEST(FormatDate, SaysTodayForToday)
    {
        // An hour before noon, local time.
        GDateTime* noon = g_date_time_new_local(2026, 10, 28, 12, 0, 0);
        const double now = static_cast<double>(g_date_time_to_unix(noon));
        g_date_time_unref(noon);
        EXPECT_EQ(FormatDate(now - 3600, now), "Today 11:00");
    }

    TEST(FormatDate, ShowsTheDateEarlierThisYearAndTheYearBefore)
    {
        GDateTime* now = g_date_time_new_local(2026, 10, 28, 12, 0, 0);
        GDateTime* march = g_date_time_new_local(2026, 3, 3, 9, 12, 0);
        GDateTime* old = g_date_time_new_local(2021, 3, 3, 9, 12, 0);
        EXPECT_EQ(FormatDate(static_cast<double>(g_date_time_to_unix(march)), static_cast<double>(g_date_time_to_unix(now))), "Mar 3, 09:12");
        EXPECT_EQ(FormatDate(static_cast<double>(g_date_time_to_unix(old)), static_cast<double>(g_date_time_to_unix(now))), "Mar 3, 2021");
        g_date_time_unref(now);
        g_date_time_unref(march);
        g_date_time_unref(old);
    }
}
