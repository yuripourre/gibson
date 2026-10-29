#include "EntryReader.h"

#include "Entries.h"
#include "TempDir.h"

#include <gtest/gtest.h>

#include <unistd.h>

namespace Gibson
{
    using TestSupport::TempDir;
    using TestSupport::TestFormats;

    namespace
    {
        Entry Read(const std::string& path, bool showHidden = false)
        {
            g_autoptr(GFile) file = g_file_new_for_path(path.c_str());
            g_autoptr(GFileInfo) info = g_file_query_info(file, EntryReader::Attributes, G_FILE_QUERY_INFO_NONE, nullptr, nullptr);
            Entry entry;
            if (info)
            {
                EntryReader{TestFormats()}.Fill(entry, info, file, showHidden);
            }
            return entry;
        }

        std::string FormatOf(const Entry& entry)
        {
            return TestFormats().Of(entry).name;
        }
    }

    TEST(EntryReader, ReadsAFile)
    {
        TempDir dir;
        dir.MakeFile("notes.txt", "hello world");
        const Entry entry = Read(dir / "notes.txt");
        EXPECT_EQ(entry.name, "notes.txt");
        EXPECT_EQ(FormatOf(entry), "document");
        EXPECT_DOUBLE_EQ(entry.size, 11);
        EXPECT_GT(entry.mtime, 0);
        EXPECT_FALSE(entry.sortKey.empty());
        EXPECT_EQ(entry.uri.rfind("file://", 0), 0u);
        EXPECT_TRUE(entry.thumb.empty());
    }

    TEST(EntryReader, CountsAFoldersItemsButNotHiddenOnes)
    {
        TempDir dir;
        dir.MakeFolder("box");
        dir.MakeFile("box/a", "");
        dir.MakeFile("box/b", "");
        dir.MakeFile("box/.hidden", "");
        const Entry entry = Read(dir / "box");
        EXPECT_EQ(FormatOf(entry), "folder");
        EXPECT_EQ(entry.childCount, 2);
        EXPECT_EQ(Read(dir / "box", true).childCount, 3);
    }

    TEST(EntryReader, NotesWhereASymlinkPoints)
    {
        TempDir dir;
        dir.MakeFile("real.txt", "x");
        ASSERT_EQ(symlink("real.txt", (dir / "link.txt").c_str()), 0);
        EXPECT_EQ(Read(dir / "link.txt").symlinkTarget, "real.txt");
        EXPECT_TRUE(Read(dir / "real.txt").symlinkTarget.empty());
    }

    TEST(EntryReader, SmallImagesShowThemselves)
    {
        TempDir dir;
        // A 1x1 PNG.
        const unsigned char png[] = {0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48, 0x44, 0x52, 0x00, 0x00, 0x00,
            0x01, 0x00, 0x00, 0x00, 0x01, 0x08, 0x06, 0x00, 0x00, 0x00, 0x1f, 0x15, 0xc4, 0x89, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x44, 0x41, 0x54,
            0x78, 0x9c, 0x63, 0x60, 0x00, 0x02, 0x00, 0x00, 0x05, 0x00, 0x01, 0x7a, 0x5e, 0xab, 0x3f, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e,
            0x44, 0xae, 0x42, 0x60, 0x82};
        dir.MakeFile("dot.png", std::string(reinterpret_cast<const char*>(png), sizeof(png)));
        const Entry entry = Read(dir / "dot.png");
        EXPECT_EQ(FormatOf(entry), "image");
        EXPECT_EQ(entry.thumb, dir / "dot.png");
    }
}
