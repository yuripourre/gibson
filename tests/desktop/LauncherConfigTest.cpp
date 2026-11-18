#include "LauncherConfig.h"

#include <gtest/gtest.h>

namespace Gibson
{
    TEST(LauncherConfig, ReadsFoldersInOrderAndTheSystem)
    {
        const LauncherConfig config = ParseLauncherConfig(
            "# written by make install\r\n"
            "path=C:\\msys64\\ucrt64\\bin\r\n"
            "\r\n"
            "path = C:\\msys64\\usr\\bin \r\n"
            "msystem=UCRT64\r\n"
            "colour=blue\n"
            "path=\n"
            "; a comment\n"
            "no equals here");
        ASSERT_EQ(config.path.size(), 2u);
        EXPECT_EQ(config.path[0], "C:\\msys64\\ucrt64\\bin");
        EXPECT_EQ(config.path[1], "C:\\msys64\\usr\\bin");
        EXPECT_EQ(config.msystem, "UCRT64");
    }

    TEST(LauncherConfig, EmptyTextIsNothing)
    {
        const LauncherConfig config = ParseLauncherConfig("");
        EXPECT_TRUE(config.path.empty());
        EXPECT_TRUE(config.msystem.empty());
    }

    TEST(PrependPath, PutsTheFoldersFirstOnce)
    {
        EXPECT_EQ(PrependPath({"C:\\msys64\\ucrt64\\bin", "C:\\msys64\\usr\\bin"}, "C:\\Windows\\system32;C:\\Windows"),
            "C:\\msys64\\ucrt64\\bin;C:\\msys64\\usr\\bin;C:\\Windows\\system32;C:\\Windows");
    }

    TEST(PrependPath, MovesAFolderAlreadyThereWithoutCaseOrSlash)
    {
        EXPECT_EQ(PrependPath({"C:\\msys64\\usr\\bin"}, "C:\\Windows;c:\\MSYS64\\usr\\bin\\;;C:\\Tools"),
            "C:\\msys64\\usr\\bin;C:\\Windows;C:\\Tools");
    }

    TEST(PrependPath, WorksWithNothingToAddOrNothingThere)
    {
        EXPECT_EQ(PrependPath({}, "C:\\Windows"), "C:\\Windows");
        EXPECT_EQ(PrependPath({"C:\\a"}, ""), "C:\\a");
        EXPECT_EQ(PrependPath({"/usr/bin"}, "/bin:/usr/bin", ':'), "/usr/bin:/bin");
    }
}
