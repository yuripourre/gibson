#include "WebPeers.h"

#include <gtest/gtest.h>

namespace Gibson
{
    TEST(WebPeers, EncodesStatsJobsAndWaiting)
    {
        WebPeerInfo peer;
        peer.fingerprint = "abc";
        peer.name = "studio";
        peer.state = "This computer";
        peer.self = true;
        peer.statsKnown = true;
        peer.cpuPercent = 40;
        peer.cores = 8;
        peer.memUsed = 8e9;
        peer.memTotal = 16e9;
        peer.gpus.push_back({"Radeon", 4e9, 16e9, false});
        peer.jobsLimit = 2;
        peer.gpuSlots = 2;
        WebPeerJob job;
        job.id = "job-1";
        job.label = "lifter-v3";
        job.running = true;
        job.progress = 0.42;
        job.message = "sampling";
        job.elapsed = 600;
        job.worker = "comfy";
        job.gpu = true;
        peer.jobs.push_back(job);
        peer.waiting.push_back({"job-2", "upscale", true, false});

        const std::string json = WebPeersJson({peer});
        EXPECT_NE(json.find("\"name\":\"studio\""), std::string::npos);
        EXPECT_NE(json.find("\"cpu\":40"), std::string::npos);
        EXPECT_NE(json.find("\"gpuSlots\":2"), std::string::npos);
        EXPECT_NE(json.find("\"gpuUsed\":1"), std::string::npos);
        EXPECT_NE(json.find("\"label\":\"lifter-v3\""), std::string::npos);
        EXPECT_NE(json.find("\"label\":\"upscale\""), std::string::npos);
        EXPECT_NE(json.find("\"jobsRunning\":1"), std::string::npos);
    }

    TEST(WebPeers, EmptyBoard)
    {
        EXPECT_EQ(WebPeersJson({}), "{\"peers\":[]}");
    }
}
