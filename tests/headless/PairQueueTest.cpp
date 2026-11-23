#include "PairQueue.h"

#include <gtest/gtest.h>

#include <optional>

namespace Gibson
{
    namespace
    {
        PairPrompt Prompt(const std::string& fingerprint, const std::string& code, const std::string& name = "studio")
        {
            return {fingerprint, name, code};
        }

        // Where an answer lands: nullopt until one comes.
        struct Heard
        {
            std::optional<bool> answer;
            PairQueue::Answer Callback()
            {
                return [this](bool accept) { answer = accept; };
            }
        };
    }

    TEST(PairQueue, OnlyTheDigitsOfACodeCount)
    {
        EXPECT_EQ(NormalizePairCode("123 456"), "123456");
        EXPECT_EQ(NormalizePairCode("123-456\n"), "123456");
        EXPECT_EQ(NormalizePairCode("abc"), "");
    }

    TEST(PairQueue, TheRightCodeAnswersItsRequestOnce)
    {
        PairQueue queue;
        Heard heard;
        queue.Add(Prompt("aa", "123456"), heard.Callback(), 0);
        PendingPair which;
        EXPECT_EQ(queue.Respond("999999", true, 1, &which), PairQueue::Outcome::NotFound);
        EXPECT_FALSE(heard.answer);
        EXPECT_EQ(queue.Respond("123 456", true, 1, &which), PairQueue::Outcome::Answered);
        EXPECT_EQ(heard.answer, true);
        EXPECT_EQ(which.fingerprint, "aa");
        EXPECT_EQ(queue.Respond("123456", true, 2), PairQueue::Outcome::NotFound);
        EXPECT_TRUE(queue.Pending(2).empty());
    }

    TEST(PairQueue, DecliningSaysNo)
    {
        PairQueue queue;
        Heard heard;
        queue.Add(Prompt("aa", "123456"), heard.Callback(), 0);
        EXPECT_EQ(queue.Respond("123456", false, 1), PairQueue::Outcome::Answered);
        EXPECT_EQ(heard.answer, false);
    }

    TEST(PairQueue, ARequestExpiresWithThePrompt)
    {
        PairQueue queue;
        Heard heard;
        queue.Add(Prompt("aa", "123456"), heard.Callback(), 100);
        ASSERT_EQ(queue.Pending(100 + PairPromptSeconds - 1).size(), 1u);
        EXPECT_TRUE(queue.Pending(100 + PairPromptSeconds).empty());
        EXPECT_EQ(queue.Respond("123456", true, 100 + PairPromptSeconds), PairQueue::Outcome::NotFound);
        // The pairing thread gave up on it already; it is not told again.
        EXPECT_FALSE(heard.answer);
    }

    TEST(PairQueue, ANewRequestFromTheSameComputerReplacesTheOld)
    {
        PairQueue queue;
        Heard first;
        Heard second;
        queue.Add(Prompt("aa", "111111"), first.Callback(), 0);
        queue.Add(Prompt("aa", "222222"), second.Callback(), 1);
        EXPECT_EQ(first.answer, false);
        const auto pending = queue.Pending(2);
        ASSERT_EQ(pending.size(), 1u);
        EXPECT_EQ(pending[0].code, "222222");
    }

    TEST(PairQueue, TwoRequestsWithOneCodeAnswerNeither)
    {
        PairQueue queue;
        Heard first;
        Heard second;
        queue.Add(Prompt("aa", "123456"), first.Callback(), 0);
        queue.Add(Prompt("bb", "123456"), second.Callback(), 0);
        EXPECT_EQ(queue.Respond("123456", true, 1), PairQueue::Outcome::Ambiguous);
        EXPECT_FALSE(first.answer);
        EXPECT_FALSE(second.answer);
    }

    TEST(PairQueue, TooManyWaitingDeclinesTheOldest)
    {
        PairQueue queue;
        Heard oldest;
        queue.Add(Prompt("f0", "100000"), oldest.Callback(), 0);
        for (size_t i = 1; i <= MaxPendingPairs; ++i)
        {
            queue.Add(Prompt("f" + std::to_string(i), std::to_string(100000 + i)), nullptr, 0);
        }
        EXPECT_EQ(oldest.answer, false);
        EXPECT_EQ(queue.Pending(0).size(), MaxPendingPairs);
    }
}
