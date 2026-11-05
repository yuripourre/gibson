#include "UpdateInbox.h"

#include "TempDir.h"

#include <glib/gstdio.h>
#include <gtest/gtest.h>

namespace Gibson
{
    namespace
    {
        constexpr uint64_t SmallSize = 5;

        struct Inbox
        {
            TestSupport::TempDir home;
            UpdateInbox inbox;

            explicit Inbox(UpdatePolicy policy = UpdatePolicy::Ask)
                : inbox{UpdateSettings{policy, home / "update"}, nullptr}
            {
            }
        };
    }

    TEST(UpdateInbox, PolicyNamesAreParsed)
    {
        EXPECT_EQ(ParseUpdatePolicy("ask"), UpdatePolicy::Ask);
        EXPECT_EQ(ParseUpdatePolicy("auto"), UpdatePolicy::Auto);
        EXPECT_EQ(ParseUpdatePolicy("off"), UpdatePolicy::Off);
        EXPECT_FALSE(ParseUpdatePolicy("yes"));
        EXPECT_FALSE(ParseUpdatePolicy(""));
    }

    TEST(UpdateInbox, AFinishedArchiveIsPlacedInAPrivateFolder)
    {
        Inbox box;
        std::string error;
        auto receiving = box.inbox.Begin(SmallSize, error);
        ASSERT_TRUE(receiving) << error;
        EXPECT_TRUE(receiving->Write("12345", SmallSize));
        EXPECT_TRUE(receiving->Commit());
        receiving.reset();
        g_autofree char* contents = nullptr;
        ASSERT_TRUE(g_file_get_contents(box.inbox.ArchivePath().c_str(), &contents, nullptr, nullptr));
        EXPECT_STREQ(contents, "12345");
        GStatBuf info{};
        ASSERT_EQ(g_stat((box.home / "update").c_str(), &info), 0);
        EXPECT_EQ(info.st_mode & 077, 0u);
    }

    TEST(UpdateInbox, AShortArchiveIsThrownAway)
    {
        Inbox box;
        std::string error;
        auto receiving = box.inbox.Begin(SmallSize, error);
        ASSERT_TRUE(receiving);
        EXPECT_TRUE(receiving->Write("123", 3));
        EXPECT_FALSE(receiving->Commit());
        receiving.reset();
        EXPECT_FALSE(g_file_test(box.inbox.ArchivePath().c_str(), G_FILE_TEST_EXISTS));
        EXPECT_FALSE(g_file_test((box.inbox.ArchivePath() + ".partial").c_str(), G_FILE_TEST_EXISTS));
    }

    TEST(UpdateInbox, TooMuchDataIsRefused)
    {
        Inbox box;
        std::string error;
        auto receiving = box.inbox.Begin(SmallSize, error);
        ASSERT_TRUE(receiving);
        EXPECT_FALSE(receiving->Write("123456", 6));
    }

    TEST(UpdateInbox, OnlyOneArrivesAtATime)
    {
        Inbox box;
        std::string error;
        auto first = box.inbox.Begin(SmallSize, error);
        ASSERT_TRUE(first);
        EXPECT_FALSE(box.inbox.Begin(SmallSize, error));
        first.reset();
        EXPECT_TRUE(box.inbox.Begin(SmallSize, error));
    }

    TEST(UpdateInbox, EmptyOversizeAndSwitchedOffAreRefused)
    {
        Inbox box;
        std::string error;
        EXPECT_FALSE(box.inbox.Begin(0, error));
        EXPECT_FALSE(box.inbox.Begin(MaxUpdateBytes + 1, error));
        Inbox off(UpdatePolicy::Off);
        EXPECT_FALSE(off.inbox.Begin(SmallSize, error));
        EXPECT_NE(error.find("off"), std::string::npos);
    }
}
