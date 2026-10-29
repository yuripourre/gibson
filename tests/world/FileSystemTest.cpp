#include "DirectoryLister.h"
#include "EntryStat.h"
#include "FileOps.h"
#include "FolderWatcher.h"

#include "Entries.h"
#include "MainLoop.h"
#include "TempDir.h"

#include <gtest/gtest.h>

#include <algorithm>

namespace Gibson
{
    using TestSupport::RunUntil;
    using TestSupport::TempDir;
    using TestSupport::TestFormats;

    namespace
    {
        std::string UriOf(const std::string& path)
        {
            g_autoptr(GFile) file = g_file_new_for_path(path.c_str());
            g_autofree char* uri = g_file_get_uri(file);
            return uri;
        }

        std::vector<std::string> Names(const std::vector<Entry>& entries)
        {
            std::vector<std::string> names;
            for (const Entry& entry : entries)
            {
                names.push_back(entry.name);
            }
            std::sort(names.begin(), names.end());
            return names;
        }
    }

    TEST(DirectoryLister, ListsAFolderOffTheMainThread)
    {
        TempDir dir;
        dir.MakeFile("a.txt", "a");
        dir.MakeFile("b.txt", "b");
        dir.MakeFile(".secret", "");
        const EntryReader reader{TestFormats()};
        DirectoryLister lister{reader};
        std::shared_ptr<Listing> listing;
        bool done = false;
        lister.List(UriOf(dir.Path()), false, 100, [&](std::shared_ptr<Listing> result, const std::string&) {
            listing = std::move(result);
            done = true;
        });
        ASSERT_TRUE(RunUntil([&] { return done; }));
        ASSERT_TRUE(listing);
        EXPECT_EQ(Names(listing->entries), (std::vector<std::string>{"a.txt", "b.txt"}));
        EXPECT_FALSE(listing->truncated);
    }

    TEST(DirectoryLister, StopsAtMaxItems)
    {
        TempDir dir;
        for (int i = 0; i < 5; ++i)
        {
            dir.MakeFile("f" + std::to_string(i), "");
        }
        const EntryReader reader{TestFormats()};
        DirectoryLister lister{reader};
        std::shared_ptr<Listing> listing;
        lister.List(UriOf(dir.Path()), false, 3, [&](std::shared_ptr<Listing> result, const std::string&) { listing = std::move(result); });
        ASSERT_TRUE(RunUntil([&] { return listing != nullptr; }));
        EXPECT_EQ(listing->entries.size(), 3u);
        EXPECT_TRUE(listing->truncated);
    }

    TEST(DirectoryLister, SaysWhyAFolderCannotBeListed)
    {
        const EntryReader reader{TestFormats()};
        DirectoryLister lister{reader};
        std::string error;
        bool done = false;
        lister.List("file:///no/such/folder/anywhere", false, 10, [&](std::shared_ptr<Listing> listing, const std::string& why) {
            EXPECT_EQ(listing, nullptr);
            error = why;
            done = true;
        });
        ASSERT_TRUE(RunUntil([&] { return done; }));
        EXPECT_FALSE(error.empty());
    }

    TEST(EntryStat, LooksUpEachFileInOrder)
    {
        TempDir dir;
        dir.MakeFile("here.txt", "x");
        const EntryReader reader{TestFormats()};
        EntryStat stats{reader};
        std::vector<Entry> entries;
        bool done = false;
        stats.Stat({UriOf(dir / "gone.txt"), UriOf(dir / "here.txt")}, [&](std::vector<Entry> result) {
            entries = std::move(result);
            done = true;
        });
        ASSERT_TRUE(RunUntil([&] { return done; }));
        ASSERT_EQ(entries.size(), 2u);
        EXPECT_TRUE(entries[0].missing);
        EXPECT_EQ(entries[0].name, "gone.txt");
        EXPECT_FALSE(entries[1].missing);
        EXPECT_EQ(entries[1].name, "here.txt");
    }

    TEST(FolderWatcher, NoticesANewFileOnce)
    {
        TempDir dir;
        FolderWatcher watcher;
        int changes = 0;
        std::string changedUri;
        watcher.Watch(UriOf(dir.Path()), [&](const std::string& uri) {
            ++changes;
            changedUri = uri;
        });
        dir.MakeFile("new.txt", "x");
        dir.MakeFile("newer.txt", "y");
        ASSERT_TRUE(RunUntil([&] { return changes > 0; }));
        // Both arrive together, after the debounce.
        RunUntil([] { return false; }, 400);
        EXPECT_EQ(changes, 1);
        EXPECT_EQ(changedUri, UriOf(dir.Path()));
        watcher.Unwatch();
        dir.MakeFile("ignored.txt", "z");
        RunUntil([] { return false; }, 400);
        EXPECT_EQ(changes, 1);
    }

    TEST(FileOps, RenamesAndMakesFolders)
    {
        TempDir dir;
        dir.MakeFile("old.txt", "x");
        FileOps ops;
        std::string renameError = "pending", mkdirError = "pending";
        ops.Rename(UriOf(dir / "old.txt"), "new.txt", [&](const std::string& error) { renameError = error; });
        ops.MakeDirectory(UriOf(dir.Path()), "Projects", [&](const std::string& error) { mkdirError = error; });
        ASSERT_TRUE(RunUntil([&] { return renameError != "pending" && mkdirError != "pending"; }));
        EXPECT_EQ(renameError, "");
        EXPECT_EQ(mkdirError, "");
        EXPECT_TRUE(g_file_test((dir / "new.txt").c_str(), G_FILE_TEST_EXISTS));
        EXPECT_FALSE(g_file_test((dir / "old.txt").c_str(), G_FILE_TEST_EXISTS));
        EXPECT_TRUE(g_file_test((dir / "Projects").c_str(), G_FILE_TEST_IS_DIR));
    }

    TEST(FileOps, SaysWhenItFails)
    {
        TempDir dir;
        FileOps ops;
        std::string error;
        ops.Rename(UriOf(dir / "missing.txt"), "x.txt", [&](const std::string& why) { error = why.empty() ? "ok" : why; });
        ASSERT_TRUE(RunUntil([&] { return !error.empty(); }));
        EXPECT_NE(error, "ok");
        std::string invalid;
        ops.MakeDirectory(UriOf(dir.Path()), "a/b", [&](const std::string& why) { invalid = why.empty() ? "ok" : why; });
        ASSERT_TRUE(RunUntil([&] { return !invalid.empty(); }));
        EXPECT_NE(invalid, "ok");
    }
}
