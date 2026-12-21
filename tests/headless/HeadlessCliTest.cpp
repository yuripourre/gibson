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

        const HeadlessCommand pair = ParseHeadlessArgs({"pair", "studio"});
        EXPECT_TRUE(pair.error.empty());
        EXPECT_EQ(pair.request, (ControlRequest{ControlVerb::Pair, "studio"}));
    }

    TEST(HeadlessCli, WrongArgumentsSayWhy)
    {
        // The pairing codes are gone: ssh is what lets a computer in.
        EXPECT_FALSE(ParseHeadlessArgs({"accept", "123456"}).error.empty());
        EXPECT_FALSE(ParseHeadlessArgs({"pending"}).error.empty());
        EXPECT_FALSE(ParseHeadlessArgs({"status", "extra"}).error.empty());
        EXPECT_FALSE(ParseHeadlessArgs({"run", "now"}).error.empty());
        EXPECT_FALSE(ParseHeadlessArgs({"pair"}).error.empty());
    }

    TEST(HeadlessCli, JobsAsSentencesOrAsTheServiceSaysThem)
    {
        const HeadlessCommand jobs = ParseHeadlessArgs({"jobs"});
        EXPECT_EQ(jobs.request.verb, ControlVerb::Jobs);
        EXPECT_FALSE(jobs.tsv);
        EXPECT_TRUE(ParseHeadlessArgs({"jobs", "--tsv"}).tsv);
        EXPECT_FALSE(ParseHeadlessArgs({"jobs", "--json"}).error.empty());
        EXPECT_EQ(ParseControlRequest(EncodeControlRequest({ControlVerb::Jobs, {}})), (ControlRequest{ControlVerb::Jobs, {}}));
    }
}
