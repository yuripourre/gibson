#include "JobList.h"

#include <gtest/gtest.h>

namespace Gibson
{
    namespace
    {
        PeerView Computer(const std::string& name, PeerState state, bool self = false)
        {
            PeerView peer;
            peer.name = name;
            peer.state = state;
            peer.self = self;
            peer.paired = true;
            return peer;
        }

        PeerGenJob Running(const std::string& label, float progress, double elapsed)
        {
            PeerGenJob job;
            job.running = true;
            job.label = label;
            job.progress = progress;
            job.elapsed = elapsed;
            return job;
        }
    }

    TEST(JobList, ThisComputerFirstThenThePairedOnesOnlineWithTheirLines)
    {
        PeerView hunyuan = Computer("Hunyuan", PeerState::Online);
        hunyuan.gen = Running("clay human views", 0.42F, 754);
        hunyuan.gen.worker = "run";
        hunyuan.gen.message = "view 3 of 8";
        hunyuan.gen.id = "elahu1pyorsc";
        hunyuan.gen.line = {{"train lora", "zkrrzzchz7c6", true, false}};
        hunyuan.otherGen = {Running("render tower", -1, 30)};
        hunyuan.otherGen[0].message = "?";
        PeerView gone = Computer("Conan", PeerState::Unreachable);
        gone.gen = Running("stale", 0.5F, 9);
        PeerView here = Computer("fedora", PeerState::Online, true);
        here.gen = Running("upscale\tframes", -1, 5);
        PeerView idle = Computer("Lingbo", PeerState::Online);

        const std::vector<JobRow> rows = JobRows({hunyuan, gone, here, idle});
        ASSERT_EQ(rows.size(), 4u);
        EXPECT_EQ(rows[0].computer, "fedora");
        EXPECT_TRUE(rows[0].here);
        EXPECT_EQ(rows[0].label, "upscale frames");
        EXPECT_EQ(rows[1].label, "clay human views");
        EXPECT_EQ(rows[1].id, "elahu1pyorsc");
        EXPECT_EQ(rows[2].label, "render tower");
        EXPECT_EQ(rows[2].message, "");
        EXPECT_FALSE(rows[3].running);
        EXPECT_EQ(rows[3].label, "train lora");

        EXPECT_EQ(JobLine(rows[1]), "Hunyuan\tthere\trunning\tclay human views\t42\t754\trun\tview 3 of 8\telahu1pyorsc");
        for (const JobRow& row : rows)
        {
            const std::optional<JobRow> back = ParseJobLine(JobLine(row));
            ASSERT_TRUE(back);
            EXPECT_EQ(back->computer, row.computer);
            EXPECT_EQ(back->running, row.running);
            EXPECT_EQ(back->label, row.label);
            EXPECT_EQ(back->id, row.id);
        }
        EXPECT_EQ(DescribeJobs(rows)[1], "Hunyuan: clay human views, 42%, 12 min, on run: view 3 of 8 [elahu1pyorsc]");
        EXPECT_EQ(DescribeJobs(rows)[3], "Hunyuan: train lora, waiting its turn [zkrrzzchz7c6]");
        EXPECT_EQ(DescribeJobs(rows)[0], "fedora (here): upscale frames, 5 s");
    }

    TEST(JobList, NoJobsIsSaidAndBadLinesAreRefused)
    {
        EXPECT_EQ(DescribeJobs({}).size(), 1u);
        EXPECT_FALSE(ParseJobLine(""));
        EXPECT_FALSE(ParseJobLine("Hunyuan\tthere\trunning\tx\t101\t5\t\t\t"));
        EXPECT_FALSE(ParseJobLine("Hunyuan\tsomewhere\trunning\tx\t-\t5\t\t\t"));
        EXPECT_FALSE(ParseJobLine("Hunyuan\tthere\trunning\tx\t-\t5\t\t"));
    }
}
