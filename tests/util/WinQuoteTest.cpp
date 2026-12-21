#include "WinQuote.h"

#include <gtest/gtest.h>

namespace Gibson
{
    TEST(QuoteWinArg, LeavesPlainWordsAlone)
    {
        EXPECT_EQ(QuoteWinArg(L"gibson-desktop.exe"), L"gibson-desktop.exe");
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

    TEST(QuotePowerShell, KeepsEverythingLiteral)
    {
        EXPECT_EQ(QuotePowerShell("plain"), "'plain'");
        EXPECT_EQ(QuotePowerShell(""), "''");
        // $, " and ; mean nothing inside single quotes; a quote is doubled.
        EXPECT_EQ(QuotePowerShell("x\"; Start-Process calc; $a"), "'x\"; Start-Process calc; $a'");
        EXPECT_EQ(QuotePowerShell("it's"), "'it''s'");
        // PowerShell ends the string at a curly single quote too (U+2018..U+201B): doubled the same.
        EXPECT_EQ(QuotePowerShell("Yuri\xE2\x80\x99s"), "'Yuri\xE2\x80\x99\xE2\x80\x99s'");
        EXPECT_EQ(QuotePowerShell("\xE2\x80\x98x\xE2\x80\x9B"), "'\xE2\x80\x98\xE2\x80\x98x\xE2\x80\x9B\xE2\x80\x9B'");
        // Other characters from that block are left alone.
        EXPECT_EQ(QuotePowerShell("\xE2\x80\x9C"), "'\xE2\x80\x9C'");
    }
}
