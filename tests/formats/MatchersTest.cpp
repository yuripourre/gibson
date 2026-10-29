#include "Matchers.h"

#include <gtest/gtest.h>

namespace Gibson
{
    TEST(MimeMatcher, ExactBeatsExtensionBeatsPrefix)
    {
        const MimeMatcher matcher{{{"application/pdf"}, {"application/"}, {"stl"}}};
        EXPECT_EQ(matcher.Score({"application/pdf", "a.pdf", false}), MatchScore::ExactMime);
        EXPECT_EQ(matcher.Score({"model/stl", "part.STL", false}), MatchScore::Extension);
        const int prefix = matcher.Score({"application/zip", "a.zip", false});
        EXPECT_GT(prefix, 0);
        EXPECT_LT(prefix, MatchScore::Extension);
        EXPECT_EQ(matcher.Score({"text/plain", "a.txt", false}), 0);
    }

    TEST(MimeMatcher, ALongerPrefixIsMoreSpecific)
    {
        const MimeMatcher shortPrefix{{{}, {"application/"}, {}}};
        const MimeMatcher longPrefix{{{}, {"application/vnd.ms-"}, {}}};
        const FileFacts excel{"application/vnd.ms-excel", "a.xls", false};
        EXPECT_GT(longPrefix.Score(excel), shortPrefix.Score(excel));
    }

    TEST(MimeMatcher, ExtensionsNeedTheirDot)
    {
        const MimeMatcher matcher{{{}, {}, {"obj"}}};
        EXPECT_GT(matcher.Score({"", "model.obj", false}), 0);
        EXPECT_EQ(matcher.Score({"", "blob", false}), 0);
        EXPECT_EQ(matcher.Score({"", "obj", false}), 0);
        EXPECT_EQ(matcher.Score({"", ".obj", false}), MatchScore::Extension);
    }

    TEST(MimeMatcher, NeverClaimsAFolder)
    {
        const MimeMatcher matcher{{{"inode/directory"}, {"inode/"}, {"d"}}};
        EXPECT_EQ(matcher.Score({"inode/directory", "x.d", true}), 0);
    }

    TEST(DirectoryMatcher, ClaimsFoldersAboveAll)
    {
        const DirectoryMatcher matcher;
        EXPECT_EQ(matcher.Score({"", "x", true}), MatchScore::Directory);
        EXPECT_EQ(matcher.Score({"inode/directory", "x", false}), 0);
        EXPECT_GT(MatchScore::Directory, MatchScore::ExactMime);
    }
}
