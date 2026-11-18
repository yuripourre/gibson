#include "Backoff.h"

#include <gtest/gtest.h>

namespace Gibson
{
    TEST(RestartBackoff, DoublesUpToThirtySeconds)
    {
        RestartBackoff backoff;
        for (const int expected : {1, 2, 4, 8, 16, 30, 30})
        {
            EXPECT_EQ(backoff.OnExit(0.5), expected);
        }
    }

    TEST(RestartBackoff, AHealthyRunStartsOver)
    {
        RestartBackoff backoff;
        backoff.OnExit(1);
        backoff.OnExit(1);
        backoff.OnExit(1);
        EXPECT_EQ(backoff.OnExit(61), 1);
        EXPECT_EQ(backoff.OnExit(1), 2);
        // Exactly a minute is not yet healthy, as in the extension.
        EXPECT_EQ(backoff.OnExit(60), 4);
    }

    TEST(RestartBackoff, TheCoverStaysWhileRestartsAreQuick)
    {
        RestartBackoff backoff;
        EXPECT_TRUE(backoff.CoverAllowed());
        backoff.OnExit(0); // waits 1, next 2
        EXPECT_TRUE(backoff.CoverAllowed());
        backoff.OnExit(0); // waits 2, next 4
        EXPECT_TRUE(backoff.CoverAllowed());
        backoff.OnExit(0); // waits 4, next 8: crash-looping
        EXPECT_FALSE(backoff.CoverAllowed());
        backoff.Reset();
        EXPECT_TRUE(backoff.CoverAllowed());
        EXPECT_EQ(backoff.OnExit(0), 1);
    }
}
