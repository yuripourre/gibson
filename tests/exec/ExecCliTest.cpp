#include "ExecCli.h"

#include <gtest/gtest.h>

namespace Gibson
{
    namespace
    {
        std::optional<ExecCommandLine> Parse(std::vector<std::string> args)
        {
            std::string error;
            return ParseExecCommandLine(args, error);
        }
    }

    TEST(ExecCli, JoinsTheCommandWithSpaces)
    {
        const auto line = Parse({"--peer", "conan", "--", "ps", "-ef"});
        ASSERT_TRUE(line);
        EXPECT_EQ(line->verb, ExecCommandLine::Verb::Run);
        EXPECT_EQ(line->peer, "conan");
        EXPECT_EQ(line->command, "ps -ef");
    }

    TEST(ExecCli, NoCommandIsTheirShell)
    {
        const auto line = Parse({"--peer", "conan", "--cwd", "~/work", "-t"});
        ASSERT_TRUE(line);
        EXPECT_TRUE(line->command.empty());
        EXPECT_EQ(line->cwd, "~/work");
        EXPECT_EQ(line->tty, std::optional<bool>(true));
    }

    TEST(ExecCli, OptionsAfterTheCommandBelongToIt)
    {
        const auto line = Parse({"--peer", "conan", "ls", "-t", "--peer"});
        ASSERT_TRUE(line);
        EXPECT_EQ(line->command, "ls -t --peer");
        EXPECT_FALSE(line->tty);
    }

    TEST(ExecCli, NeedsAPeer)
    {
        EXPECT_FALSE(Parse({"ls"}));
        EXPECT_FALSE(Parse({"--peer"}));
        EXPECT_FALSE(Parse({}));
        EXPECT_FALSE(Parse({"--bogus", "--peer", "x"}));
    }

    TEST(ExecCli, ListsPeers)
    {
        const auto line = Parse({"peers", "--json"});
        ASSERT_TRUE(line);
        EXPECT_EQ(line->verb, ExecCommandLine::Verb::Peers);
        EXPECT_TRUE(line->json);
        EXPECT_FALSE(Parse({"peers", "--x"}));
    }
}
