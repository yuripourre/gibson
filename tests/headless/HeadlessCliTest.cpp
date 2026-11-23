#include "HeadlessCli.h"

#include <gtest/gtest.h>

namespace Gibson
{
    TEST(HeadlessCli, NoArgumentsRunsIt)
    {
        EXPECT_TRUE(ParseHeadlessArgs({}).run);
        EXPECT_TRUE(ParseHeadlessArgs({"run"}).run);
        EXPECT_TRUE(ParseHeadlessArgs({"--help"}).help);
    }

    TEST(HeadlessCli, CommandsAskTheRunningOne)
    {
        const HeadlessCommand status = ParseHeadlessArgs({"status"});
        EXPECT_FALSE(status.run);
        EXPECT_TRUE(status.error.empty());
        EXPECT_EQ(status.request.verb, ControlVerb::Status);
        EXPECT_EQ(ParseHeadlessArgs({"pending"}).request.verb, ControlVerb::Pending);

        const HeadlessCommand accept = ParseHeadlessArgs({"accept", "123-456"});
        EXPECT_TRUE(accept.error.empty());
        EXPECT_EQ(accept.request, (ControlRequest{ControlVerb::Accept, "123456"}));
        EXPECT_EQ(ParseHeadlessArgs({"decline", "654321"}).request, (ControlRequest{ControlVerb::Decline, "654321"}));
    }

    TEST(HeadlessCli, WrongArgumentsSayWhy)
    {
        EXPECT_FALSE(ParseHeadlessArgs({"accept"}).error.empty());
        EXPECT_FALSE(ParseHeadlessArgs({"accept", "abc"}).error.empty());
        EXPECT_FALSE(ParseHeadlessArgs({"status", "extra"}).error.empty());
        EXPECT_FALSE(ParseHeadlessArgs({"run", "now"}).error.empty());
        EXPECT_FALSE(ParseHeadlessArgs({"pair"}).error.empty());
    }
}
