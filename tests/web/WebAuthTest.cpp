#include "WebAuth.h"

#include "TempDir.h"

#include <sys/stat.h>

#include <gtest/gtest.h>

#include <algorithm>

namespace Gibson
{
    TEST(WebAuth, MakesAnEightDigitPin)
    {
        WebAuth auth;
        EXPECT_EQ(auth.Pin().size(), 8u);
        EXPECT_EQ(auth.PinText().size(), 9u);
        EXPECT_EQ(auth.PinText()[4], '-');
        EXPECT_NE(WebAuth().Pin(), WebAuth().Pin());
    }

    TEST(WebAuth, AcceptsThePinWithOrWithoutTheDashAndGivesAToken)
    {
        WebAuth auth{"12345678"};
        std::string token;
        EXPECT_EQ(auth.Login("a", "1234-5678", 0, token), LoginResult::Ok);
        EXPECT_EQ(token.size(), 64u);
        EXPECT_TRUE(auth.Valid(token));
        EXPECT_FALSE(auth.Valid(""));
        EXPECT_FALSE(auth.Valid("nope"));
        std::string other;
        EXPECT_EQ(auth.Login("a", "12345678", 1, other), LoginResult::Ok);
        EXPECT_NE(token, other);
    }

    TEST(WebAuth, RefusesAWrongPinAndGivesNoToken)
    {
        WebAuth auth{"12345678"};
        std::string token;
        EXPECT_EQ(auth.Login("a", "1234567", 0, token), LoginResult::Wrong);
        EXPECT_EQ(auth.Login("a", "123456789", 0, token), LoginResult::Wrong);
        EXPECT_TRUE(token.empty());
    }

    TEST(WebAuth, LocksAnAddressAfterTooManyWrongPinsEvenForTheRightOne)
    {
        WebAuth auth{"12345678"};
        std::string token;
        for (int i = 0; i < MaxFailuresPerAddress; ++i)
        {
            EXPECT_EQ(auth.Login("a", "00000000", i, token), LoginResult::Wrong);
        }
        EXPECT_EQ(auth.Login("a", "12345678", 10, token), LoginResult::Locked);
        EXPECT_EQ(auth.Login("b", "12345678", 10, token), LoginResult::Ok);
        EXPECT_EQ(auth.Login("a", "12345678", FailureWindowSeconds + 10, token), LoginResult::Ok);
    }

    TEST(WebAuth, LocksEveryoneWhenManyAddressesGuess)
    {
        WebAuth auth{"12345678"};
        std::string token;
        for (int i = 0; i < MaxFailuresInAll; ++i)
        {
            EXPECT_EQ(auth.Login("host" + std::to_string(i), "00000000", i, token), LoginResult::Wrong);
        }
        EXPECT_EQ(auth.Login("fresh", "12345678", 30, token), LoginResult::Locked);
    }

    TEST(WebAuth, TheKeyLogsInWhileGuessersHaveLockedThePin)
    {
        // Someone on the network used up every PIN try: the QR code's key still works.
        WebAuth auth{"12345678"};
        ASSERT_EQ(auth.Key().size(), LoginKeyDigits);
        EXPECT_TRUE(std::all_of(auth.Key().begin(), auth.Key().end(), [](char c) { return c >= '0' && c <= '9'; }));
        EXPECT_NE(WebAuth{"12345678"}.Key(), auth.Key());
        std::string token;
        for (int i = 0; i < MaxFailuresInAll; ++i)
        {
            auth.Login("host" + std::to_string(i), "00000000", i, token);
        }
        ASSERT_EQ(auth.Login("phone", "12345678", 30, token), LoginResult::Locked);
        // A wrong key is refused, and does not count as a try.
        EXPECT_EQ(auth.Login("phone", std::string(LoginKeyDigits, '0'), 30, token), LoginResult::Wrong);
        token.clear();
        EXPECT_EQ(auth.Login("phone", auth.Key(), 30, token), LoginResult::Ok);
        EXPECT_TRUE(auth.Valid(token));
    }

    TEST(WebAuth, LetsGoOfTheOldestSessionWhenFull)
    {
        WebAuth auth{"12345678"};
        std::string first;
        ASSERT_EQ(auth.Login("a", "12345678", 0, first), LoginResult::Ok);
        std::string last;
        for (int i = 0; i < 64; ++i)
        {
            ASSERT_EQ(auth.Login("a", "12345678", 0, last), LoginResult::Ok);
        }
        EXPECT_FALSE(auth.Valid(first));
        EXPECT_TRUE(auth.Valid(last));
    }

    TEST(WebAuth, ForgetsGuessesOnceTheyAgeOut)
    {
        WebAuth auth{"12345678"};
        std::string token;
        for (int i = 0; i < MaxFailuresInAll - 1; ++i)
        {
            EXPECT_EQ(auth.Login("host" + std::to_string(i), "00000000", 0, token), LoginResult::Wrong);
        }
        // Long after, the old guesses count for nothing, from anyone.
        for (int i = 0; i < MaxFailuresPerAddress - 1; ++i)
        {
            EXPECT_EQ(auth.Login("host0", "00000000", FailureWindowSeconds + 1, token), LoginResult::Wrong);
        }
        EXPECT_EQ(auth.Login("host0", "12345678", FailureWindowSeconds + 2, token), LoginResult::Ok);
    }

    TEST(WebAuth, KeepsThePinKeyAndSessionsForTheNextToServe)
    {
        TestSupport::TempDir folder;
        const std::string path = folder.Path() + "/auth";
        std::string token;
        WebAuth first;
        ASSERT_TRUE(first.Persist(path));
        ASSERT_EQ(first.Login("a", first.Pin(), 0, token), LoginResult::Ok);

        WebAuth next;
        ASSERT_TRUE(next.Persist(path));
        EXPECT_EQ(next.Pin(), first.Pin());
        EXPECT_EQ(next.Key(), first.Key());
        EXPECT_TRUE(next.Valid(token));
        struct stat info{};
        ASSERT_EQ(stat(path.c_str(), &info), 0);
        EXPECT_EQ(info.st_mode & 0777, 0600u);
    }
}
