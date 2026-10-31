#include "Untrusted.h"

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
}
