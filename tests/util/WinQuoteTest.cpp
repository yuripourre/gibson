#include "WinQuote.h"

#include <gtest/gtest.h>

namespace Gibson
{
    TEST(QuoteWinArg, LeavesPlainWordsAlone)
    {
        EXPECT_EQ(QuoteWinArg(L"gibson.exe"), L"gibson.exe");
        EXPECT_EQ(QuoteWinArg(L"C:\\msys64\\usr\\bin\\"), L"C:\\msys64\\usr\\bin\\");
    }

    TEST(QuoteWinArg, QuotesSpacesQuotesAndNothing)
    {
        EXPECT_EQ(QuoteWinArg(L""), L"\"\"");
        EXPECT_EQ(QuoteWinArg(L"C:\\Program Files\\Gibson"), L"\"C:\\Program Files\\Gibson\"");
        EXPECT_EQ(QuoteWinArg(L"say \"hi\""), L"\"say \\\"hi\\\"\"");
    }

    TEST(QuoteWinArg, DoublesBackslashesBeforeTheClosingQuote)
    {
        // CommandLineToArgvW would read `\"` as a quote inside the argument.
        EXPECT_EQ(QuoteWinArg(L"C:\\a b\\"), L"\"C:\\a b\\\\\"");
        EXPECT_EQ(QuoteWinArg(L"a\\\"b c"), L"\"a\\\\\\\"b c\"");
    }

    TEST(JoinWinArgs, SeparatesWithSpaces)
    {
        EXPECT_EQ(JoinWinArgs({L"bash", L"apply update.sh", L""}), L"bash \"apply update.sh\" \"\"");
        EXPECT_EQ(JoinWinArgs({}), L"");
    }
}
