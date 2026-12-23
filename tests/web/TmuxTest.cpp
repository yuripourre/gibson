#include "Tmux.h"

#include <gtest/gtest.h>

namespace Gibson
{
    TEST(IsGibsonSession, OnlyAcceptsOurOwnNames)
    {
        EXPECT_TRUE(IsGibsonSession("gibson-cmd-12-1700000"));
        EXPECT_FALSE(IsGibsonSession("gibson-cmd-"));
        EXPECT_FALSE(IsGibsonSession("work"));
        EXPECT_FALSE(IsGibsonSession("gibson-cmd-1;reboot"));
        EXPECT_FALSE(IsGibsonSession("gibson-cmd-1 2"));
        EXPECT_FALSE(IsGibsonSession("gibson-cmd-$(x)"));
        EXPECT_FALSE(IsGibsonSession("gibson-cmd-" + std::string(200, 'a')));
    }

    TEST(ParseSessions, KeepsOnlyGibsonSessions)
    {
        const auto sessions = ParseSessions("gibson-cmd-1-5\t1700000000\t1\tclaude\t/home/me/gibson\nmine\t1\t0\tbash\t/\n"
                                            "gibson-cmd-2-6\t1700000100\t0\tnpm\t/srv\nbroken line\n");
        ASSERT_EQ(sessions.size(), 2u);
        EXPECT_EQ(sessions[0].name, "gibson-cmd-1-5");
        EXPECT_EQ(sessions[0].attached, 1);
        EXPECT_EQ(sessions[0].command, "claude");
        EXPECT_EQ(sessions[0].path, "/home/me/gibson");
        EXPECT_EQ(sessions[1].created, 1700000100);
    }

    TEST(CapturePaneArgv, ReadsThatSessionExactly)
    {
        EXPECT_EQ(CapturePaneArgv("gibson-cmd-1"),
            (std::vector<std::string>{"tmux", "-u", "-L", "gibson", "capture-pane", "-p", "-J", "-S", "-2000", "-t", "=gibson-cmd-1:"}));
    }
}
