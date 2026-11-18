#include "sharing/UpdateCommands.h"

#include "TempDir.h"

#include <gtest/gtest.h>

#include <algorithm>

namespace Gibson
{
    TEST(UpdateCommands, ASourceTreeHasACMakeListsAndAMakefile)
    {
        TestSupport::TempDir home;
        EXPECT_FALSE(IsSourceTree(home.Path()));
        EXPECT_FALSE(IsSourceTree(""));
        home.MakeFile("CMakeLists.txt", "project(Gibson)");
        EXPECT_FALSE(IsSourceTree(home.Path()));
        home.MakeFile("Makefile", "all:");
        EXPECT_TRUE(IsSourceTree(home.Path()));
    }

    TEST(UpdateCommands, TheArchiveLeavesOutTheBuildHistoryAndCaches)
    {
        const std::vector<std::string> command = ArchiveCommand("/src/gibson", "/tmp/out.tar.gz");
        EXPECT_EQ(command.front(), "tar");
        const auto has = [&](const std::string& part) { return std::find(command.begin(), command.end(), part) != command.end(); };
        EXPECT_TRUE(has("--exclude=./build"));
        EXPECT_TRUE(has("--exclude=./.git"));
        EXPECT_TRUE(has("--exclude=./.cache"));
        EXPECT_TRUE(has("/src/gibson"));
        EXPECT_TRUE(has("/tmp/out.tar.gz"));
    }

    TEST(UpdateCommands, TheInstallerOutlivesGibsonInASystemdUnitOrASessionOfItsOwn)
    {
        const std::vector<std::string> unit = ApplyCommand("/s/apply.sh", "/a.tar.gz", "/src", "ana", "gibson-update-1", true);
#ifndef _WIN32
        EXPECT_EQ(unit.front(), "systemd-run");
        EXPECT_EQ(unit[unit.size() - 3], "/a.tar.gz");
        EXPECT_NE(std::find(unit.begin(), unit.end(), "--unit=gibson-update-1"), unit.end());
        const std::vector<std::string> session = ApplyCommand("/s/apply.sh", "/a.tar.gz", "/src", "ana", "gibson-update-1", false);
        EXPECT_EQ(session.front(), "setsid");
        EXPECT_EQ(session.back(), "ana");
#else
        EXPECT_EQ(unit.front(), "powershell.exe");
        EXPECT_NE(unit.back().find("ana"), std::string::npos);
        (void)ApplyCommand("/s/apply.sh", "/a.tar.gz", "/src", "ana", "gibson-update-1", false);
#endif
    }
}
