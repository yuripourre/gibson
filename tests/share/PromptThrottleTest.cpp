#include "PromptThrottle.h"

#include <gtest/gtest.h>

namespace Gibson
{
    namespace
    {
        constexpr double Start = 1000;
    }

    TEST(PromptThrottle, OnePromptAtATime)
    {
        PromptThrottle throttle;
        EXPECT_TRUE(throttle.TryBegin("a", Start));
        EXPECT_FALSE(throttle.TryBegin("b", Start + 1));
        throttle.End("a", true, Start + 2);
        EXPECT_TRUE(throttle.TryBegin("b", Start + 3));
    }

    TEST(PromptThrottle, ADeclinedPeerWaitsOutTheCooldown)
    {
        PromptThrottle throttle;
        EXPECT_TRUE(throttle.TryBegin("a", Start));
        throttle.End("a", false, Start);
        EXPECT_FALSE(throttle.TryBegin("a", Start + DeclineCooldownSeconds - 1));
        EXPECT_TRUE(throttle.TryBegin("a", Start + DeclineCooldownSeconds + 1));
    }

    TEST(PromptThrottle, ADeclineDoesNotBlockOthers)
    {
        PromptThrottle throttle;
        EXPECT_TRUE(throttle.TryBegin("a", Start));
        throttle.End("a", false, Start);
        EXPECT_TRUE(throttle.TryBegin("b", Start + 1));
    }

    TEST(PromptThrottle, OnlySoManyPromptsAMinute)
    {
        PromptThrottle throttle;
        for (int i = 0; i < MaxPromptsPerMinute; ++i)
        {
            ASSERT_TRUE(throttle.TryBegin("peer" + std::to_string(i), Start + i));
            throttle.End("peer" + std::to_string(i), true, Start + i);
        }
        EXPECT_FALSE(throttle.TryBegin("late", Start + MaxPromptsPerMinute));
        EXPECT_TRUE(throttle.TryBegin("late", Start + PromptWindowSeconds + MaxPromptsPerMinute));
    }
}
