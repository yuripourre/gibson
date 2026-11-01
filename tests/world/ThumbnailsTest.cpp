#include "Thumbnails.h"

#include <gtest/gtest.h>

namespace Gibson
{
    TEST(CommandProgramBasename, SkipsLeadingAssignmentsAndUsesTheProgram)
    {
        EXPECT_EQ(CommandProgramBasename("firefox"), "firefox");
        EXPECT_EQ(CommandProgramBasename("/usr/bin/firefox --new-window"), "firefox");
        EXPECT_EQ(CommandProgramBasename("FOO=bar gnome-terminal --window"), "gnome-terminal");
        EXPECT_TRUE(CommandProgramBasename("").empty());
        EXPECT_TRUE(CommandProgramBasename("FOO=bar").empty());
    }

    TEST(PickCommandAppCandidate, PrefersAShownAppWithTheSameExecutable)
    {
        const std::vector<std::pair<std::string, bool>> candidates{{"gnome-terminal", false}, {"gnome-terminal", true},
            {"firefox", true}};
        EXPECT_EQ(PickCommandAppCandidate("firefox", candidates), 2u);
        EXPECT_EQ(PickCommandAppCandidate("gnome-terminal", candidates), 1u);
        EXPECT_FALSE(PickCommandAppCandidate("ssh", candidates).has_value());
    }

    TEST(PickCommandAppCandidate, IgnoresHiddenAppsWhenNoneAreShown)
    {
        const std::vector<std::pair<std::string, bool>> candidates{{"gnome-terminal", false}};
        EXPECT_FALSE(PickCommandAppCandidate("gnome-terminal", candidates).has_value());
    }
}
