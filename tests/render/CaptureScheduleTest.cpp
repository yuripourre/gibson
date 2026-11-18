#include "CaptureSchedule.h"
#include "Thumbs.h"

#include <gtest/gtest.h>

namespace Gibson
{
    TEST(CaptureSchedule, SlowsDownWhileNothingChanges)
    {
        int delay = CaptureSchedule::FastestMs;
        for (const int expected : {400, 800, 1600, 2000, 2000})
        {
            delay = CaptureSchedule::NextDelayMs(delay, false);
            EXPECT_EQ(delay, expected);
        }
        EXPECT_EQ(CaptureSchedule::NextDelayMs(delay, true), CaptureSchedule::FastestMs);
        EXPECT_EQ(CaptureSchedule::NextDelayMs(0, false), CaptureSchedule::FastestMs);
    }

    TEST(CaptureSchedule, StaysWithinItsShareOfTime)
    {
        EXPECT_EQ(CaptureSchedule::WithinBudgetMs(200, 5), 200);
        EXPECT_EQ(CaptureSchedule::WithinBudgetMs(200, 40), 360);
    }

    TEST(IsShellIconPath, ProgramsAndShortcuts)
    {
        EXPECT_TRUE(IsShellIconPath("C:\\Program Files\\Mozilla Firefox\\firefox.exe"));
        EXPECT_TRUE(IsShellIconPath("C:\\Users\\me\\Desktop\\Code.LNK"));
        EXPECT_FALSE(IsShellIconPath("/usr/share/icons/hicolor/128x128/apps/firefox.png"));
        EXPECT_FALSE(IsShellIconPath("C:\\tools.exe\\readme"));
        EXPECT_FALSE(IsShellIconPath("exe"));
    }
}
