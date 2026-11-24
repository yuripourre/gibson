#include "SelfStats.h"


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
        snapshot.gpus = {{"GPU", 403, 1000}, {"iGPU", 25, 200}};
        const PeerStats stats = StatsFromSnapshot(snapshot);
        ASSERT_EQ(stats.gpus.size(), 2u);
        EXPECT_EQ(stats.gpus[0], (VideoMemory{"GPU", 400, 1000}));
        EXPECT_EQ(stats.gpus[1], (VideoMemory{"iGPU", 26, 200}));
        // The second GPU moving is worth telling too.
        SystemSnapshot busier = snapshot;
        busier.gpus[1].used = 100;
        EXPECT_FALSE(WorthSending(stats, StatsFromSnapshot(snapshot)));
        EXPECT_TRUE(WorthSending(stats, StatsFromSnapshot(busier)));
    }

    TEST(ApplyPorts, ListeningPortsAreSortedWithTheirExposure)
    {
        SystemSnapshot snapshot = Snapshot(0, 0);
        snapshot.listening = {8080, 22, 11434};
        snapshot.exposed = {8080};
        PeerStats stats = StatsFromSnapshot(snapshot);
        ApplyPorts(stats, snapshot, {});
        ASSERT_EQ(stats.ports.size(), 3u);
        EXPECT_EQ(stats.ports[0], (PeerPort{22, PortListening}));
        EXPECT_EQ(stats.ports[1], (PeerPort{8080, PortListening | PortExposed}));
        EXPECT_EQ(stats.ports[2], (PeerPort{11434, PortListening}));
    }

    TEST(PortNames, NameTheProcessAndTheServiceButNotTheUser)
    {
        SystemSnapshot snapshot = Snapshot(0, 0);
        snapshot.listening = {22, 27500, 41389, 48577};
        snapshot.listenerOwners[27500] = {{}, "passim"};
        snapshot.listenerOwners[41389] = {"claude", {}};
        snapshot.listenerOwners[48577] = {"hermes", {}};
        // Only a user, and nothing in the catalog for it: nothing to tell.
        snapshot.listenerOwners[22] = {{}, "root"};
        ServiceCatalog catalog;
        catalog.Add(*ParseServiceSpec("id=dns\nports=53\nusers=passim\n"));
        catalog.Add(*ParseServiceSpec("id=hermes\nprocesses=hermes\n"));
        PeerStats stats = StatsFromSnapshot(snapshot);
        ApplyPorts(stats, snapshot, {});
        const std::vector<PeerPortName> names = PortNames(stats, snapshot, catalog);
        ASSERT_EQ(names.size(), 3u);
        EXPECT_EQ(names[0], (PeerPortName{27500, "dns", ""}));
        EXPECT_EQ(names[1], (PeerPortName{41389, "", "claude"}));
        EXPECT_EQ(names[2], (PeerPortName{48577, "hermes", "hermes"}));
    }

    TEST(PortNames, ComfyUiIsNamedOnlyWhenTheCommandIsComfyUi)
    {
        SystemSnapshot snapshot = Snapshot(0, 0);
        snapshot.listening = {8188, 8189};
        snapshot.listenerOwners[8188] = {"python3", {}, "/home/x/ComfyUI python main.py"};
        snapshot.listenerOwners[8189] = {"python3", {}, "python main.py"};
        ServiceCatalog catalog;
        catalog.Add(*ParseServiceSpec("id=comfyui\nports=8188, 8189\ncmdline=*comfy*\n"));
        PeerStats stats = StatsFromSnapshot(snapshot);
        ApplyPorts(stats, snapshot, {});
        const std::vector<PeerPortName> names = PortNames(stats, snapshot, catalog);
        ASSERT_EQ(names.size(), 2u);
        EXPECT_EQ(names[0], (PeerPortName{8188, "comfyui", "python3"}));
        EXPECT_EQ(names[1], (PeerPortName{8189, "", "python3"}));
    }

    TEST(ApplyPorts, InstalledOnlyWhenNotRunning)
    {
        SystemSnapshot snapshot = Snapshot(0, 0);
        snapshot.listening = {11434};
        PeerStats stats = StatsFromSnapshot(snapshot);
        ApplyPorts(stats, snapshot, {9000, 11434});
        ASSERT_EQ(stats.ports.size(), 2u);
        EXPECT_EQ(stats.ports[0], (PeerPort{9000, PortInstalled}));
        EXPECT_EQ(stats.ports[1], (PeerPort{11434, PortListening}));
    }

    TEST(WorthSending, PortChangeIsSent)
    {
        SystemSnapshot snapshot = Snapshot(0.30f, 400);
        PeerStats sent = StatsFromSnapshot(snapshot);
        ApplyPorts(sent, snapshot, {});
        PeerStats next = sent;
        EXPECT_FALSE(WorthSending(sent, next));
        next.ports.push_back({11434, PortListening});
        EXPECT_TRUE(WorthSending(sent, next));
    }

    TEST(SteppedCpuTemp, MovesInWholeStepsAndHoldsOnAnEdge)
    {
        EXPECT_EQ(SteppedCpuTemp(0, 0), 0);
        EXPECT_EQ(SteppedCpuTemp(0, 62.4), 60);
        // Around 62.5 the rounding would flip every second: it holds what was told.
        EXPECT_EQ(SteppedCpuTemp(60, 62.6), 60);
        EXPECT_EQ(SteppedCpuTemp(60, 64.9), 60);
        EXPECT_EQ(SteppedCpuTemp(60, 65.1), 65);
        EXPECT_EQ(SteppedCpuTemp(65, 58.0), 60);
        // The sensor went away.
        EXPECT_EQ(SteppedCpuTemp(65, 0), 0);
    }

    TEST(SelfStats, TheInterfacesToldAreTheLinksWithTheirAddresses)
    {
        SystemSnapshot snapshot;
        snapshot.links = {{"enp2s0", true, false, 0, 0, false}, {"wlp8s0", true, false, 0, 0, true}, {"wg0", true, true, 0, 0, false}};
        const std::vector<Iface> ifaces{{"enp2s0", ParseIpv4("192.168.50.178"), ParseIpv4("255.255.255.0"), 0},
            {"wlp8s0", ParseIpv4("192.168.50.141"), ParseIpv4("255.255.255.0"), 0}};
        const std::vector<PeerLink> links = LinksFromSnapshot(snapshot, ifaces);
        EXPECT_EQ(links, (std::vector<PeerLink>{{"enp2s0", "192.168.50.178", 'e', true}, {"wlp8s0", "192.168.50.141", 'w', true}, {"wg0", "", 'v', true}}));
        snapshot.links.assign(12, snapshot.links[0]);
        EXPECT_EQ(LinksFromSnapshot(snapshot, ifaces).size(), MaxPeerLinks);
    }
}
