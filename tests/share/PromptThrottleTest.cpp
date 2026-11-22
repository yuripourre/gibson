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
        EXPECT_TRUE(throttle.TryBegin("a", "10.0.0.1", Start));
        EXPECT_FALSE(throttle.TryBegin("b", "10.0.0.2", Start + 1));
        throttle.End("a", "10.0.0.1", true, Start + 2);
        EXPECT_TRUE(throttle.TryBegin("b", "10.0.0.2", Start + 3));
    }

    TEST(PromptThrottle, ADeclinedPeerWaitsOutTheCooldown)
    {
        PromptThrottle throttle;
        EXPECT_TRUE(throttle.TryBegin("a", "10.0.0.1", Start));
        throttle.End("a", "10.0.0.1", false, Start);
        EXPECT_FALSE(throttle.TryBegin("a", "10.0.0.1", Start + DeclineCooldownSeconds - 1));
        EXPECT_TRUE(throttle.TryBegin("a", "10.0.0.1", Start + DeclineCooldownSeconds + 1));
    }

    TEST(PromptThrottle, ADeclineDoesNotBlockOthers)
    {
        PromptThrottle throttle;
        EXPECT_TRUE(throttle.TryBegin("a", "10.0.0.1", Start));
        throttle.End("a", "10.0.0.1", false, Start);
        EXPECT_TRUE(throttle.TryBegin("b", "10.0.0.2", Start + 1));
    }

    TEST(PromptThrottle, ANewCertificateFromADeclinedAddressWaitsToo)
    {
        PromptThrottle throttle;
        EXPECT_TRUE(throttle.TryBegin("a", "10.0.0.1", Start));
        throttle.End("a", "10.0.0.1", false, Start);
        EXPECT_FALSE(throttle.TryBegin("made-up", "10.0.0.1", Start + 1));
        EXPECT_TRUE(throttle.TryBegin("made-up", "10.0.0.1", Start + DeclineCooldownSeconds + 1));
    }

    TEST(PromptThrottle, OnlySoManyPromptsAMinute)
    {
        PromptThrottle throttle;
        for (int i = 0; i < MaxPromptsPerMinute; ++i)
        {
            ASSERT_TRUE(throttle.TryBegin("peer" + std::to_string(i), "10.0.0." + std::to_string(i), Start + i));
            throttle.End("peer" + std::to_string(i), "10.0.0." + std::to_string(i), true, Start + i);
        }
        EXPECT_FALSE(throttle.TryBegin("late", "10.0.0.99", Start + MaxPromptsPerMinute));
        EXPECT_TRUE(throttle.TryBegin("late", "10.0.0.99", Start + PromptWindowSeconds + MaxPromptsPerMinute));
    }
}
