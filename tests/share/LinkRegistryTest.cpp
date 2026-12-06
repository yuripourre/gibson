#include "LinkRegistry.h"
#include "WorkerPool.h"

#include "Wire.h"

#include <gtest/gtest.h>

#include <atomic>

namespace Gibson
{
    namespace
    {
        const std::string Low(FingerprintChars, '1');
        const std::string High(FingerprintChars, '9');

        std::shared_ptr<ControlLink> Link(bool outgoing)
        {
            return std::make_shared<ControlLink>(outgoing);
        }
    }

    TEST(LinkRegistry, TheLinkTheLowerIdDialedWinsWhenBothDialed)
    {
        // This computer is Low: the link it dialed (outgoing) is the preferred one.
        LinkRegistry registry;
        const auto incoming = Link(false);
        const auto outgoing = Link(true);
        ASSERT_TRUE(registry.Install(High, Low, incoming));
        EXPECT_TRUE(registry.Install(High, Low, outgoing));
        EXPECT_TRUE(incoming->Done());
        EXPECT_FALSE(outgoing->Done());
        // And the other way round: the preferred one stays when the other arrives late.
        const auto late = Link(false);
        EXPECT_FALSE(registry.Install(High, Low, late));
        EXPECT_EQ(registry.All().size(), 1u);
    }

    TEST(LinkRegistry, ADeadPreferredLinkIsReplacedByAnyOther)
    {
        LinkRegistry registry;
        const auto first = Link(true);
        ASSERT_TRUE(registry.Install(High, Low, first));
        first->Shut();
        EXPECT_TRUE(registry.Install(High, Low, Link(false)));
    }

    TEST(LinkRegistry, ReleaseOnlyRemovesTheCurrentLink)
    {
        LinkRegistry registry;
        const auto old = Link(true);
        const auto current = Link(true);
        ASSERT_TRUE(registry.Install(High, Low, old));
        ASSERT_TRUE(registry.Install(High, Low, current));
        EXPECT_FALSE(registry.Release(High, old));
        EXPECT_EQ(registry.All().size(), 1u);
        EXPECT_TRUE(registry.Release(High, current));
        EXPECT_TRUE(registry.All().empty());
    }

    TEST(LinkRegistry, SubscriptionsGoWithTheLink)
    {
        LinkRegistry registry;
        ASSERT_TRUE(registry.Install(High, Low, Link(true)));
        registry.Subscribe(High);
        EXPECT_TRUE(registry.HasSubscribers());
        registry.Drop(High);
        EXPECT_FALSE(registry.HasSubscribers());
        EXPECT_TRUE(registry.All().empty());
    }

    TEST(WorkerPool, WaitReturnsWhenTheWorkersAreDone)
    {
        WorkerPool pool;
        std::atomic<int> ran{0};
        for (int i = 0; i < 8; ++i)
        {
            pool.Spawn([&] { ++ran; });
        }
        pool.Wait(10);
        EXPECT_EQ(ran, 8);
    }

    TEST(WorkerPool, ClosingStopsPostedWorkAndTellsLoopsToStop)
    {
        WorkerPool pool;
        EXPECT_FALSE(pool.Stopping());
        const auto alive = pool.Alive();
        EXPECT_FALSE(alive.expired());
        pool.Close();
        EXPECT_TRUE(pool.Stopping());
        EXPECT_TRUE(alive.expired());
    }

    TEST(WorkerPool, ThreadsCountedByAScopeAreWaitedFor)
    {
        WorkerPool pool;
        std::atomic<bool> release{false};
        std::thread outside([&] {
            WorkerScope scope(pool);
            while (!release)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
        });
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        const auto start = std::chrono::steady_clock::now();
        std::thread letGo([&] {
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
            release = true;
        });
        pool.Wait(10);
        EXPECT_GE(std::chrono::steady_clock::now() - start, std::chrono::milliseconds(150));
        outside.join();
        letGo.join();
    }
}
