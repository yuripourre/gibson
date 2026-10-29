#include "Text.h"

#include "TempDir.h"

#include <gtest/gtest.h>

namespace Gibson
{
    TEST(Lines, SplitsOnNewlines)
    {
        EXPECT_EQ(Lines("a\nb\n"), (std::vector<std::string>{"a", "b"}));
        EXPECT_EQ(Lines("a\n\nb"), (std::vector<std::string>{"a", "", "b"}));
        EXPECT_TRUE(Lines("").empty());
    }

    TEST(Words, SplitsOnRunsOfWhitespace)
    {
        EXPECT_EQ(Words("  MemTotal:   16 kB\t"), (std::vector<std::string>{"MemTotal:", "16", "kB"}));
        EXPECT_TRUE(Words("   ").empty());
    }

    TEST(ValueOf, ReadsTheKeyedLine)
    {
        const std::string stat = "anon_thp 4\nanon 12345\nfile 99\n";
        EXPECT_EQ(ValueOf(stat, "anon"), 12345u);
        EXPECT_EQ(ValueOf(stat, "file"), 99u);
        EXPECT_EQ(ValueOf(stat, "shmem"), 0u);
    }

    TEST(ToNumber, ReadsTheLeadingNumber)
    {
        EXPECT_EQ(ToNumber("42\n"), 42u);
        EXPECT_EQ(ToNumber("  7 rest"), 7u);
        EXPECT_EQ(ToNumber("x1"), 0u);
        EXPECT_EQ(ToNumber(""), 0u);
    }

    TEST(ReadText, ReadsAFileOrNothing)
    {
        TestSupport::TempDir dir;
        dir.MakeFile("a", "hello");
        EXPECT_EQ(ReadText(dir / "a"), "hello");
        EXPECT_EQ(ReadText(dir / "missing"), "");
    }
}
