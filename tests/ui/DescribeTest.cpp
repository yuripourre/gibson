#include "Describe.h"

#include "Entries.h"
#include "WorldEntries.h"

#include <gtest/gtest.h>

namespace Gibson
{
    using TestSupport::TestFormats;
    using TestSupport::MakeEntry;

    TEST(DescribeEntry, FilesShowSizeAndDate)
    {
        Entry entry = MakeEntry("report.pdf", "document", 2.5e6);
        EXPECT_EQ(DescribeEntry(TestFormats(), entry, "", nullptr, 0), "2.5 MB");
        entry.mtime = 1000;
        EXPECT_NE(DescribeEntry(TestFormats(), entry, "", nullptr, 1000).find("2.5 MB  ·  Today"), std::string::npos);
        entry.symlinkTarget = "../elsewhere.pdf";
        EXPECT_NE(DescribeEntry(TestFormats(), entry, "", nullptr, 0).find("\nLinks to ../elsewhere.pdf"), std::string::npos);
    }

    TEST(DescribeEntry, FoldersCountTheirItems)
    {
        EXPECT_EQ(DescribeEntry(TestFormats(), MakeEntry("a", "folder", 0, 1), "", nullptr, 0), "1 item");
        EXPECT_EQ(DescribeEntry(TestFormats(), MakeEntry("a", "folder", 0, 12), "", nullptr, 0), "12 items");
        EXPECT_EQ(DescribeEntry(TestFormats(), MakeEntry("a", "folder", 0, 100), "", nullptr, 0), "100+ items");
    }

    TEST(DescribeEntry, LinksShowTheirAddress)
    {
        Entry entry = MakeEntry("example.com", "link");
        entry.uri = "https://example.com/x";
        EXPECT_EQ(DescribeEntry(TestFormats(), entry, "", nullptr, 0), "https://example.com/x");
    }

    TEST(DescribeEntry, MissingFilesSayWhereTheyWere)
    {
        Entry entry = MakeEntry("gone.txt");
        entry.uri = "file:///home/someone/gone.txt";
        entry.missing = true;
        EXPECT_EQ(DescribeEntry(TestFormats(), entry, "", nullptr, 0), "Missing: /home/someone/gone.txt");
    }

    TEST(DescribeEntry, GatewaysSayWhereTheyLead)
    {
        Entry door = MakeEntry("↑ Home", "gateway");
        door.uri = "file:///home/someone";
        EXPECT_EQ(DescribeEntry(TestFormats(), door, "", nullptr, 0), "Up to /home/someone");
        door.uri = WorldUri;
        EXPECT_EQ(DescribeEntry(TestFormats(), door, "", nullptr, 0), "Back to the world");
    }

    TEST(DescribeEntry, CommandsSayHowTheyAreDoing)
    {
        const Entry entry = MakeEntry("Build", "command");
        EXPECT_EQ(DescribeEntry(TestFormats(), entry, "make", nullptr, 0), "make\nDouble-click to run it in a terminal");
        CommandState state;
        state.status = CommandState::Status::Running;
        state.startedAt = 0;
        state.memoryBytes = 3e8;
        state.cpuPercent = 12.7;
        state.processes = 1;
        EXPECT_EQ(DescribeEntry(TestFormats(), entry, "make", &state, 125), "make\nRunning for 2m · 300 MB · 12% CPU · 1 process");
        state.status = CommandState::Status::Exited;
        state.exitCode = 1;
        state.endedAt = 10'000'000;
        EXPECT_EQ(DescribeEntry(TestFormats(), entry, "make", &state, 55), "make\nExited with 1, 45s ago");
        state.status = CommandState::Status::Closed;
        EXPECT_EQ(DescribeEntry(TestFormats(), entry, "make", &state, 55), "make\nTerminal closed 45s ago");
    }
}
