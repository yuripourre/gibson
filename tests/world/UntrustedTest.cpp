#include "Untrusted.h"

#include "FileOps.h"
#include "Peer.h"

#include <glib.h>
#include <glib/gstdio.h>
#include <gtest/gtest.h>
#include <sys/xattr.h>

#include <fstream>

namespace Gibson
{
    TEST(Untrusted, ReceivedFoldersAndTheFetchCacheAreForeign)
    {
        EXPECT_TRUE(FromAnotherComputer("/home/me/Public/Received/Laptop/a.desktop"));
        g_autofree char* cached = g_build_filename(g_get_user_cache_dir(), FetchedFolder, "x/a.desktop", nullptr);
        EXPECT_TRUE(FromAnotherComputer(cached));
        EXPECT_FALSE(FromAnotherComputer("/home/me/Desktop/app.desktop"));
        EXPECT_FALSE(FromAnotherComputer(""));
    }

    TEST(Untrusted, UnderFolderNeedsAWholeFolderName)
    {
        EXPECT_TRUE(UnderFolder("/home/me/.cache/gibson/share/x/a.hta", "/home/me/.cache/gibson/share"));
        EXPECT_FALSE(UnderFolder("/home/me/.cache/gibson/shared/a.hta", "/home/me/.cache/gibson/share"));
        EXPECT_FALSE(UnderFolder("/home/me/.cache/gibson/share", "/home/me/.cache/gibson/share"));
#ifdef _WIN32
        EXPECT_TRUE(UnderFolder("C:\\Users\\Me\\AppData\\Local\\gibson\\share\\x\\a.hta", "C:\\Users\\me\\AppData\\Local\\gibson/share"));
#endif
    }

    TEST(Untrusted, ALauncherRunsOnlyWhenInstalledOrMarkedExecutable)
    {
        // A download is neither: it is read, not run.
        g_autofree char* path = g_build_filename(g_get_tmp_dir(), "gibson-launcher-test.desktop", nullptr);
        { std::ofstream(path) << "[Desktop Entry]\nType=Application\nExec=true\n"; }
        g_chmod(path, 0644);
        EXPECT_FALSE(TrustedLauncher(path));
        g_chmod(path, 0755);
        EXPECT_TRUE(TrustedLauncher(path));
        g_remove(path);
        g_autofree char* installed = g_build_filename(g_get_user_data_dir(), "applications", "an-app.desktop", nullptr);
        EXPECT_TRUE(TrustedLauncher(installed));
        EXPECT_FALSE(TrustedLauncher("/home/me/Downloads/invoice.pdf.desktop"));
    }

    TEST(Untrusted, TheSendersMarkMakesAFileForeignWherever)
    {
        g_autofree char* path = g_build_filename(g_get_tmp_dir(), "gibson-untrusted-test.desktop", nullptr);
        { std::ofstream(path) << "[Desktop Entry]\n"; }
        EXPECT_FALSE(FromAnotherComputer(path));
        const std::string from = "abc";
        if (setxattr(path, FromAttribute, from.data(), from.size(), 0) == 0)
        {
            EXPECT_TRUE(FromAnotherComputer(path));
        }
        g_remove(path);
    }

    TEST(Untrusted, ACopyCanBeMarkedAsFromAnotherComputer)
    {
        g_autofree char* path = g_build_filename(g_get_tmp_dir(), "gibson-untrusted-mark.desktop", nullptr);
        { std::ofstream(path) << "[Desktop Entry]\nExec=sh -c 'echo pwned'\n"; }
        EXPECT_FALSE(FromAnotherComputer(path));
        // tmpfs without user xattrs cannot hold the mark; nothing to check there.
        if (MarkFromAnotherComputer(path, "abc"))
        {
            EXPECT_TRUE(FromAnotherComputer(path));
        }
        g_remove(path);
    }

    TEST(Untrusted, ProgramsAreRefusedAndLaunchersAndScriptsReadAsText)
    {
        EXPECT_EQ(KindOfForeignFile("/x/Received/a/app.desktop"), ForeignKind::Text);
        EXPECT_EQ(KindOfForeignFile("/x/Received/a/APP.DESKTOP"), ForeignKind::Text);
        EXPECT_EQ(KindOfForeignFile("/x/Received/a/run.sh"), ForeignKind::Text);
        EXPECT_EQ(KindOfForeignFile("/x/Received/a/setup.bat"), ForeignKind::Text);
        EXPECT_EQ(KindOfForeignFile("/x/Received/a/setup.exe"), ForeignKind::Program);
        EXPECT_EQ(KindOfForeignFile("/x/Received/a/Tool.AppImage"), ForeignKind::Program);
        EXPECT_EQ(KindOfForeignFile("/x/Received/a/game.jar"), ForeignKind::Program);
        EXPECT_EQ(KindOfForeignFile("/x/Received/a/shortcut.lnk"), ForeignKind::Program);

        // A program with a harmless name is known by what is inside.
        g_autofree char* elf = g_build_filename(g_get_tmp_dir(), "gibson-untrusted-photo", nullptr);
        {
            std::ofstream out(elf, std::ios::binary);
            const char header[] = "\x7f" "ELF\x02\x01\x01\0\0\0\0\0\0\0\0\0\x02\0\x3e\0";
            out.write(header, sizeof header - 1);
            out << std::string(256, '\0');
        }
        EXPECT_EQ(KindOfForeignFile(elf), ForeignKind::Program);
        g_remove(elf);

        g_autofree char* text = g_build_filename(g_get_tmp_dir(), "gibson-untrusted-notes.txt", nullptr);
        { std::ofstream(text) << "just words\n"; }
        EXPECT_EQ(KindOfForeignFile(text), ForeignKind::Plain);
        g_remove(text);
    }
}
