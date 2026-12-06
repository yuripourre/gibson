#include "UpdateCommands.h"

#include "TempDir.h"

#include <gtest/gtest.h>
#include <iterator>
#include <set>
#include <fstream>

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

    // scripts/source-excludes.txt is the one list; the tar commands here and in scripts/gibson-update repeat it.
    TEST(UpdateCommands, EveryPlaceThatArchivesTheSourceLeavesOutWhatTheListSays)
    {
        std::ifstream list(std::string(GIBSON_SOURCE_DIR) + "/scripts/source-excludes.txt");
        ASSERT_TRUE(list.good());
        std::set<std::string> names;
        for (std::string line; std::getline(list, line);)
        {
            if (!line.empty() && line[0] != '#')
            {
                names.insert("--exclude=./" + line);
            }
        }
        ASSERT_FALSE(names.empty());
        std::set<std::string> inCode;
        for (const std::string& part : ArchiveCommand("/src", "/tmp/a.tar.gz"))
        {
            if (part.rfind("--exclude=", 0) == 0)
            {
                inCode.insert(part);
            }
        }
        EXPECT_EQ(inCode, names);
        std::ifstream script(std::string(GIBSON_SOURCE_DIR) + "/scripts/gibson-update");
        const std::string text((std::istreambuf_iterator<char>(script)), std::istreambuf_iterator<char>());
        std::set<std::string> inScript;
        for (size_t at = text.find("\"--exclude="); at != std::string::npos; at = text.find("\"--exclude=", at + 1))
        {
            inScript.insert(text.substr(at + 1, text.find('"', at + 1) - at - 1));
        }
        EXPECT_EQ(inScript, names);
    }

    TEST(UpdateCommands, TheArchiveLeavesOutTheBuildHistoryAndCaches)
    {
        const std::vector<std::string> command = ArchiveCommand("/src/gibson", "/tmp/out.tar.gz");
        EXPECT_EQ(command.front(), "tar");
        const auto has = [&](const std::string& part) { return std::find(command.begin(), command.end(), part) != command.end(); };
        EXPECT_TRUE(has("--exclude=./build"));
        // Other build folders (build-asan, build-deploy…) are as big and would pass the size limit.
        EXPECT_TRUE(has("--exclude=./build-*"));
        EXPECT_TRUE(has("--exclude=./.git"));
        EXPECT_TRUE(has("--exclude=./.cache"));
        // The live ISO and a job's outputs are not source, and are gigabytes.
        EXPECT_TRUE(has("--exclude=./dist"));
        EXPECT_TRUE(has("--exclude=./gibson-out"));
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
        // Each argument as it is: a quote in a computer's name stays a quote.
        const std::vector<std::string> quoted = ApplyCommand("/s/apply.sh", "/a.tar.gz", "/src", "ana's pc", "gibson-update-1", false);
        EXPECT_EQ(quoted, (std::vector<std::string>{"bash", "/s/apply.sh", "/a.tar.gz", "/src", "ana's pc"}));
        EXPECT_EQ(unit.front(), "bash");
#endif
    }

    TEST(UpdateCommands, TheInstallEndsWhenItsLogSaysDoneOrFailed)
    {
        EXPECT_FALSE(InstallLogEnded(""));
        EXPECT_FALSE(InstallLogEnded("== update from ana\n12 files changed\n"));
        EXPECT_TRUE(InstallLogEnded("done\n"));
        EXPECT_TRUE(InstallLogEnded("12 files changed\ndone\n"));
        EXPECT_TRUE(InstallLogEnded("FAILED: The new version did not build.\n"));
        // A line that only starts with the word is not the end.
        EXPECT_FALSE(InstallLogEnded("12 files changed\ndone with the copy, building\n"));
    }
}
