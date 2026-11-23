#include "Names.h"

#include <gtest/gtest.h>

#include <set>

namespace Gibson
{
    TEST(Names, AcceptsOrdinaryNames)
    {
        EXPECT_TRUE(ValidFileName("photo.jpg"));
        EXPECT_TRUE(ValidFileName("Ünïcode ✓.txt"));
        EXPECT_TRUE(ValidFileName("with space"));
    }

    TEST(Names, RefusesTricks)
    {
        EXPECT_FALSE(ValidFileName(""));
        EXPECT_FALSE(ValidFileName("."));
        EXPECT_FALSE(ValidFileName(".."));
        EXPECT_FALSE(ValidFileName(".hidden"));
        EXPECT_FALSE(ValidFileName("a/b"));
        EXPECT_FALSE(ValidFileName(std::string("a\0b", 3)));
        EXPECT_FALSE(ValidFileName("tab\there"));
        EXPECT_FALSE(ValidFileName("new\nline"));
        EXPECT_FALSE(ValidFileName("bad\xff\xfe"));
        EXPECT_FALSE(ValidFileName("invoice\xE2\x80\xAE" "fdp.exe"));
        EXPECT_FALSE(ValidFileName(std::string(MaxNameBytes + 1, 'a')));
        EXPECT_TRUE(ValidFileName(std::string(MaxNameBytes, 'a')));
        // A Windows folder separator, which walks out of the shared folder there.
        EXPECT_FALSE(ValidFileName("a\\..\\..\\secret.docx"));
    }

    TEST(Names, RefusesWhatWindowsReadsAsSomethingElse)
    {
        EXPECT_TRUE(ValidWindowsFileName("photo.jpg"));
        EXPECT_TRUE(ValidWindowsFileName("console.log"));
        EXPECT_TRUE(ValidWindowsFileName("COM10.txt"));
        EXPECT_FALSE(ValidWindowsFileName("a\\b"));
        EXPECT_FALSE(ValidWindowsFileName("C:evil"));
        EXPECT_FALSE(ValidWindowsFileName("file.txt:stream"));
        EXPECT_FALSE(ValidWindowsFileName("what?.txt"));
        EXPECT_FALSE(ValidWindowsFileName("trailing."));
        EXPECT_FALSE(ValidWindowsFileName("trailing "));
        EXPECT_FALSE(ValidWindowsFileName("CON"));
        EXPECT_FALSE(ValidWindowsFileName("nul.txt"));
        EXPECT_FALSE(ValidWindowsFileName("Com1.tar.gz"));
        EXPECT_FALSE(ValidWindowsFileName("lpt9"));
        EXPECT_FALSE(ValidWindowsFileName("AUX .txt"));
    }

    TEST(Names, RelativePathsNeedEveryPartValid)
    {
        EXPECT_TRUE(ValidRelativePath(""));
        EXPECT_TRUE(ValidRelativePath("a/b/c.txt"));
        EXPECT_FALSE(ValidRelativePath("/abs"));
        EXPECT_FALSE(ValidRelativePath("a/../b"));
        EXPECT_FALSE(ValidRelativePath("a//b"));
        EXPECT_FALSE(ValidRelativePath("a/"));
    }

    TEST(Names, SanitizeStripsControlAndBidi)
    {
        EXPECT_EQ(SanitizeText("a\x01" "b\xE2\x80\xAE" "c\xE2\x81\xA6" "d", 64), "abcd");
        EXPECT_EQ(SanitizeText("", 64), "?");
        EXPECT_EQ(SanitizeText("\x01\x02", 64), "?");
        EXPECT_EQ(SanitizeText("bad\xff" "utf", 64), "badutf");
    }

    TEST(Names, SanitizeStripsInvisibleFormatCharacters)
    {
        // Zero-width space, zero-width joiner, left-to-right mark and BOM: "Bob" stays "Bob".
        EXPECT_EQ(SanitizeText("B\xE2\x80\x8B" "o\xE2\x80\x8D" "b\xE2\x80\x8E" "\xEF\xBB\xBF", 64), "Bob");
    }

    TEST(Names, SanitizeCutsAtACharacterBoundary)
    {
        // Each é is two bytes; five bytes fit two of them.
        EXPECT_EQ(SanitizeText("\xC3\xA9\xC3\xA9\xC3\xA9", 5), "\xC3\xA9\xC3\xA9");
    }

    TEST(Names, UniqueNameCountsUp)
    {
        std::set<std::string> taken{"a.txt", "a (2).txt"};
        const auto isTaken = [&](const std::string& n) { return taken.count(n) > 0; };
        EXPECT_EQ(UniqueName("b.txt", isTaken), "b.txt");
        EXPECT_EQ(UniqueName("a.txt", isTaken), "a (3).txt");
        taken.insert("noext");
        EXPECT_EQ(UniqueName("noext", isTaken), "noext (2)");
    }
}
