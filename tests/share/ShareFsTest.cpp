#include "ShareFs.h"

#include "TempDir.h"

#include <gtest/gtest.h>

#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>

namespace Gibson
{
    namespace
    {
        std::vector<std::string> Names(const std::vector<ShareItem>& items)
        {
            std::vector<std::string> names;
            for (const ShareItem& item : items)
            {
                names.push_back(item.name);
            }
            std::sort(names.begin(), names.end());
            return names;
        }
    }

    TEST(ShareFs, ListsOnlyFilesAndFoldersThatHaveSafeNames)
    {
        TestSupport::TempDir root;
        root.MakeFile("a.txt", "x");
        root.MakeFile(".secret", "x");
        root.MakeFolder("docs");
        root.MakeFolder("Received");
        root.MakeFile("docs/b.txt", "y");
        ASSERT_EQ(symlink("/etc/passwd", (root / "link").c_str()), 0);
        ShareFs fs;
        ASSERT_TRUE(fs.Open(root.Path()));
        std::vector<ShareItem> items;
        std::string error;
        ASSERT_TRUE(fs.List("", 100, items, error));
        EXPECT_EQ(Names(items), (std::vector<std::string>{"a.txt", "docs"}));
        items.clear();
        ASSERT_TRUE(fs.List("docs", 100, items, error));
        EXPECT_EQ(Names(items), (std::vector<std::string>{"b.txt"}));
    }

    TEST(ShareFs, ListsWhatWasAddedSinceTheLastListing)
    {
        TestSupport::TempDir root;
        root.MakeFile("a.txt", "x");
        ShareFs fs;
        ASSERT_TRUE(fs.Open(root.Path()));
        std::vector<ShareItem> items;
        std::string error;
        ASSERT_TRUE(fs.List("", 100, items, error));
        root.MakeFile("b.txt", "y");
        items.clear();
        ASSERT_TRUE(fs.List("", 100, items, error));
        EXPECT_EQ(Names(items), (std::vector<std::string>{"a.txt", "b.txt"}));
    }

    TEST(ShareFs, StopsAtTheLimit)
    {
        TestSupport::TempDir root;
        for (int i = 0; i < 10; ++i)
        {
            root.MakeFile("f" + std::to_string(i));
        }
        ShareFs fs;
        ASSERT_TRUE(fs.Open(root.Path()));
        std::vector<ShareItem> items;
        std::string error;
        ASSERT_TRUE(fs.List("", 3, items, error));
        EXPECT_EQ(items.size(), 3u);
    }

    TEST(ShareFs, RefusesPathsOutsideTheFolder)
    {
        TestSupport::TempDir root;
        TestSupport::TempDir outside;
        outside.MakeFile("loot.txt", "secret");
        root.MakeFolder("docs");
        ASSERT_EQ(symlink(outside.Path().c_str(), (root / "docs/escape").c_str()), 0);
        ASSERT_EQ(symlink((outside / "loot.txt").c_str(), (root / "loot-link").c_str()), 0);
        ShareFs fs;
        ASSERT_TRUE(fs.Open(root.Path()));
        std::vector<ShareItem> items;
        std::string error;
        uint64_t size = 0;
        EXPECT_FALSE(fs.List("..", 10, items, error));
        EXPECT_FALSE(fs.List("docs/escape", 10, items, error));
        EXPECT_FALSE(fs.List("/etc", 10, items, error));
        EXPECT_EQ(fs.OpenRead("docs/escape/loot.txt", size, error), -1);
        EXPECT_EQ(fs.OpenRead("loot-link", size, error), -1);
        EXPECT_EQ(fs.OpenRead("../x", size, error), -1);
    }

    TEST(ShareFs, RefusesAFifoAndTheReceivedFolder)
    {
        TestSupport::TempDir root;
        ASSERT_EQ(mkfifo((root / "pipe").c_str(), 0600), 0);
        root.MakeFolder("Received/ana");
        root.MakeFile("Received/ana/x.txt", "x");
        ShareFs fs;
        ASSERT_TRUE(fs.Open(root.Path()));
        std::string error;
        uint64_t size = 0;
        EXPECT_EQ(fs.OpenRead("pipe", size, error), -1);
        EXPECT_EQ(fs.OpenRead("Received/ana/x.txt", size, error), -1);
    }

    TEST(ShareFs, ReadsARegularFile)
    {
        TestSupport::TempDir root;
        root.MakeFile("a.txt", "hello");
        ShareFs fs;
        ASSERT_TRUE(fs.Open(root.Path()));
        std::string error;
        uint64_t size = 0;
        const int fd = fs.OpenRead("a.txt", size, error);
        ASSERT_GE(fd, 0);
        EXPECT_EQ(size, 5u);
        close(fd);
    }

    TEST(ShareFs, ReceivesIntoTheSendersFolderWithoutOverwriting)
    {
        TestSupport::TempDir root;
        ShareFs fs;
        ASSERT_TRUE(fs.Open(root.Path()));
        std::string error, finalName;
        for (int round = 0; round < 2; ++round)
        {
            ShareFs::Writer writer;
            ASSERT_TRUE(fs.BeginReceive("ana", "", "a.txt", 3, "fp", writer, error)) << error;
            ASSERT_TRUE(writer.Write("abc", 3));
            ASSERT_TRUE(writer.Commit(finalName));
            EXPECT_EQ(finalName, round == 0 ? "a.txt" : "a (2).txt");
        }
        EXPECT_TRUE(g_file_test((root / "Received/ana/a.txt").c_str(), G_FILE_TEST_IS_REGULAR));
        EXPECT_TRUE(g_file_test((root / "Received/ana/a (2).txt").c_str(), G_FILE_TEST_IS_REGULAR));
        struct stat info;
        ASSERT_EQ(stat((root / "Received/ana/a.txt").c_str(), &info), 0);
        EXPECT_EQ(info.st_mode & 0777, 0644u);
    }

    TEST(ShareFs, ReceivedFilesCannotBeExecutable)
    {
        TestSupport::TempDir root;
        ShareFs fs;
        ASSERT_TRUE(fs.Open(root.Path()));
        std::string error, finalName;
        ShareFs::Writer writer;
        ASSERT_TRUE(fs.BeginReceive("ana", "", "run.sh", 1, "fp", writer, error));
        ASSERT_TRUE(writer.Write("x", 1));
        ASSERT_TRUE(writer.Commit(finalName));
        struct stat info;
        ASSERT_EQ(stat((root / "Received/ana/run.sh").c_str(), &info), 0);
        EXPECT_EQ(info.st_mode & 0111, 0u);
    }

    TEST(ShareFs, ARefusedOrShortReceiveLeavesNothingBehind)
    {
        TestSupport::TempDir root;
        ShareFs fs;
        ASSERT_TRUE(fs.Open(root.Path()));
        std::string error, finalName;
        {
            ShareFs::Writer writer;
            ASSERT_TRUE(fs.BeginReceive("ana", "", "a.txt", 10, "fp", writer, error));
            ASSERT_TRUE(writer.Write("abc", 3));
            EXPECT_FALSE(writer.Commit(finalName));
        }
        {
            ShareFs::Writer writer;
            ASSERT_TRUE(fs.BeginReceive("ana", "", "b.txt", 2, "fp", writer, error));
            EXPECT_FALSE(writer.Write("abc", 3));
        }
        // More than the disk has, or a bad name or folder, is refused.
        ShareFs::Writer huge;
        EXPECT_FALSE(fs.BeginReceive("ana", "", "c.txt", ~0ull / 2, "fp", huge, error));
        EXPECT_FALSE(fs.BeginReceive("ana", "", "../c.txt", 1, "fp", huge, error));
        EXPECT_FALSE(fs.BeginReceive("ana", "../..", "c.txt", 1, "fp", huge, error));
        EXPECT_FALSE(fs.BeginReceive("..", "", "c.txt", 1, "fp", huge, error));
        std::vector<ShareItem> items;
        std::string listError;
        EXPECT_TRUE(g_file_test((root / "Received/ana").c_str(), G_FILE_TEST_IS_DIR));
        GDir* dir = g_dir_open((root / "Received/ana").c_str(), 0, nullptr);
        ASSERT_NE(dir, nullptr);
        EXPECT_EQ(g_dir_read_name(dir), nullptr);
        g_dir_close(dir);
    }

    TEST(ShareFs, ReceivesWholeFolders)
    {
        TestSupport::TempDir root;
        ShareFs fs;
        ASSERT_TRUE(fs.Open(root.Path()));
        std::string error, finalName;
        ASSERT_TRUE(fs.MakeReceivedFolder("ana", "", "trip", error));
        ASSERT_TRUE(fs.MakeReceivedFolder("ana", "trip", "day1", error));
        ShareFs::Writer writer;
        ASSERT_TRUE(fs.BeginReceive("ana", "trip/day1", "p.jpg", 1, "fp", writer, error));
        ASSERT_TRUE(writer.Write("x", 1));
        ASSERT_TRUE(writer.Commit(finalName));
        EXPECT_TRUE(g_file_test((root / "Received/ana/trip/day1/p.jpg").c_str(), G_FILE_TEST_IS_REGULAR));
    }

    TEST(ShareFs, SweepsLeftoverPartials)
    {
        TestSupport::TempDir root;
        root.MakeFolder("Received/ana");
        root.MakeFile("Received/ana/.gibson-partial-1234", "x");
        root.MakeFile("Received/ana/keep.txt", "x");
        ShareFs fs;
        ASSERT_TRUE(fs.Open(root.Path()));
        fs.SweepPartials();
        EXPECT_FALSE(g_file_test((root / "Received/ana/.gibson-partial-1234").c_str(), G_FILE_TEST_EXISTS));
        EXPECT_TRUE(g_file_test((root / "Received/ana/keep.txt").c_str(), G_FILE_TEST_EXISTS));
    }

    TEST(ShareFs, MakesAFolderNameSafe)
    {
        EXPECT_EQ(ShareFs::SafeFolderName("Ana's PC", "abcdef0123"), "Ana's PC");
        EXPECT_EQ(ShareFs::SafeFolderName("a/b", "abcdef0123"), "a_b");
        EXPECT_EQ(ShareFs::SafeFolderName("..", "abcdef0123"), "peer-abcdef01");
        EXPECT_EQ(ShareFs::SafeFolderName(".hidden", "abcdef0123"), "hidden");
    }
}
