#include "SelfStats.h"

#include "OllamaStatus.h"

#include <gtest/gtest.h>

namespace Gibson
{
    namespace
    {
        SystemSnapshot Snapshot(float cpu, double memUsed)
        {
            SystemSnapshot snapshot;
            snapshot.cpu = cpu;
            snapshot.cores.resize(4);
            snapshot.memTotal = 1000;
            snapshot.memUsed = memUsed;
            return snapshot;
        }
    }

    TEST(SelfStats, CpuMovesInFivePercentSteps)
    {
        EXPECT_EQ(StatsFromSnapshot(Snapshot(0.31f, 0)).cpuPercent, 30);
        EXPECT_EQ(StatsFromSnapshot(Snapshot(0.33f, 0)).cpuPercent, 35);
        EXPECT_EQ(StatsFromSnapshot(Snapshot(0.30f, 0)), StatsFromSnapshot(Snapshot(0.3199f, 0)));
        EXPECT_EQ(StatsFromSnapshot(Snapshot(2.5f, 0)).cpuPercent, 100);
    }

    TEST(SelfStats, MemoryJitterBelowAPercentSendsNothingNew)
    {
        EXPECT_EQ(StatsFromSnapshot(Snapshot(0.1f, 400)), StatsFromSnapshot(Snapshot(0.1f, 403)));
        EXPECT_NE(StatsFromSnapshot(Snapshot(0.1f, 400)), StatsFromSnapshot(Snapshot(0.1f, 420)));
        EXPECT_EQ(StatsFromSnapshot(Snapshot(0.1f, 0)).cores, 4);
        EXPECT_TRUE(StatsFromSnapshot(Snapshot(0.1f, 0)).known);
    }

    TEST(SelfStats, DisksAreCappedAndStepped)
    {
        SystemSnapshot snapshot = Snapshot(0, 0);
        for (size_t i = 0; i < MaxPeerDisks + 3; ++i)
        {
            Disk disk;
            disk.path = "/d" + std::to_string(i);
            disk.total = 10000;
            disk.used = 5003;
            snapshot.disks.push_back(disk);
        }
        const PeerStats stats = StatsFromSnapshot(snapshot);
        ASSERT_EQ(stats.disks.size(), MaxPeerDisks);
        EXPECT_DOUBLE_EQ(stats.disks[0].used, 5000);
    }

    TEST(WorthSending, NoiseAroundAStepIsNotSent)
    {
        const PeerStats sent = StatsFromSnapshot(Snapshot(0.30f, 400));
        EXPECT_FALSE(WorthSending(sent, StatsFromSnapshot(Snapshot(0.35f, 410))));
        EXPECT_FALSE(WorthSending(sent, StatsFromSnapshot(Snapshot(0.25f, 390))));
    }

    TEST(WorthSending, RealMovesAndANewShapeAre)
    {
        const PeerStats sent = StatsFromSnapshot(Snapshot(0.30f, 400));
        EXPECT_TRUE(WorthSending(PeerStats{}, sent));
        EXPECT_TRUE(WorthSending(sent, StatsFromSnapshot(Snapshot(0.40f, 400))));
        EXPECT_TRUE(WorthSending(sent, StatsFromSnapshot(Snapshot(0.30f, 430))));
        SystemSnapshot more = Snapshot(0.30f, 400);
        more.cores.resize(8);
        EXPECT_TRUE(WorthSending(sent, StatsFromSnapshot(more)));
    }

    TEST(SelfStats, VramStepsLikeMemory)
    {
        SystemSnapshot snapshot = Snapshot(0, 0);
        snapshot.vramTotal = 1000;
        snapshot.vramUsed = 403;
        snapshot.vramName = "GPU";
        const PeerStats stats = StatsFromSnapshot(snapshot);
        EXPECT_DOUBLE_EQ(stats.vramUsed, 400);
        EXPECT_DOUBLE_EQ(stats.vramTotal, 1000);
        EXPECT_EQ(stats.vramName, "GPU");
    }

    TEST(ApplyOllama, RunningFromListeningPort)
    {
        SystemSnapshot snapshot = Snapshot(0, 0);
        snapshot.listening.push_back(OllamaApiPort);
        PeerStats stats = StatsFromSnapshot(snapshot);
        ApplyOllama(stats, snapshot, false);
        EXPECT_TRUE(stats.ollamaRunning);
        EXPECT_TRUE(stats.ollamaInstalled);
    }

    TEST(WorthSending, OllamaChangeIsSent)
    {
        SystemSnapshot snapshot = Snapshot(0.30f, 400);
        PeerStats sent = StatsFromSnapshot(snapshot);
        ApplyOllama(sent, snapshot, false);
        PeerStats next = sent;
        next.ollamaRunning = true;
        next.ollamaInstalled = true;
        EXPECT_TRUE(WorthSending(sent, next));
    }
}
