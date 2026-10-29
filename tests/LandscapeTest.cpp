#include "Landscape.h"
#include "Obelisk.h"
#include "River.h"
#include "Sky.h"
#include "Wall.h"

#include <gtest/gtest.h>

#include <algorithm>

namespace Gibson
{
    namespace
    {
        const District Here{0, -10, 20};

        Socket Connection(const std::string& remote, int remotePort, bool established = true, bool outgoing = true, uint64_t inode = 0)
        {
            Socket socket;
            socket.remote = remote;
            socket.remotePort = remotePort;
            socket.localPort = 40000 + remotePort;
            socket.established = established;
            socket.outgoing = outgoing;
            socket.inode = inode;
            return socket;
        }

        std::vector<std::string> Texts(const LandGeometry& geometry)
        {
            std::vector<std::string> texts;
            for (const LandLabel& label : geometry.labels)
            {
                texts.push_back(label.text);
            }
            return texts;
        }

        bool Has(const std::vector<std::string>& texts, const std::string& text)
        {
            return std::find(texts.begin(), texts.end(), text) != texts.end();
        }

        // Always the same roll, so pulses are predictable.
        Random Fixed(double value)
        {
            return [value]() { return value; };
        }
    }

    TEST(Snap, MovesOnlyInWholeSteps)
    {
        float value = 0.5f;
        Snap(value, 0.54f, 0.1f);
        EXPECT_FLOAT_EQ(value, 0.5f);
        Snap(value, 0.63f, 0.1f);
        EXPECT_FLOAT_EQ(value, 0.6f);
        // Jitter back across the boundary stays put.
        Snap(value, 0.55f, 0.1f);
        EXPECT_FLOAT_EQ(value, 0.6f);
    }

    TEST(Hash, IsStableAndSpreadsNames)
    {
        EXPECT_EQ(Hash("1.2.3.4"), Hash("1.2.3.4"));
        EXPECT_NE(Hash("1.2.3.4"), Hash("1.2.3.5"));
        EXPECT_NE(Hash("1.2.3.4"), Hash("1.2.3.4", 7));
        const float unit = Unit(Hash("example"));
        EXPECT_GE(unit, 0);
        EXPECT_LT(unit, 1);
    }

    TEST(DistrictBehind, StandsBehindTheWorld)
    {
        const District district = DistrictBehind(2, 1, 10, 6);
        EXPECT_FLOAT_EQ(district.ox, 2);
        // The world's back edge is at z = -2; the district is further back.
        EXPECT_LT(district.oz, -2);
        EXPECT_FLOAT_EQ(district.worldWidth, 10);
    }

    TEST(AggregateRemotes, GroupsByHostBusiestFirst)
    {
        const auto remotes = AggregateRemotes(
            {Connection("b", 443), Connection("a", 443), Connection("b", 80), Connection("b", 443, false)}, {}, 24);
        ASSERT_EQ(remotes.size(), 2u);
        EXPECT_EQ(remotes[0].address, "b");
        EXPECT_EQ(remotes[0].count, 3);
        EXPECT_EQ(remotes[0].established, 2);
        EXPECT_EQ(remotes[0].ports, (std::vector<int>{443, 80}));
        EXPECT_EQ(remotes[1].address, "a");
    }

    TEST(AggregateRemotes, ListsEachPortOnce)
    {
        // Three connections in to our port 8123 from one host, each from its own port.
        std::vector<Socket> sockets;
        for (int remotePort : {50001, 50002, 50003})
        {
            Socket socket = Connection("a", remotePort, true, false);
            socket.localPort = 8123;
            sockets.push_back(socket);
        }
        sockets.push_back(Connection("a", 443));
        sockets.push_back(Connection("a", 443));
        const auto remotes = AggregateRemotes(sockets, {}, 24);
        ASSERT_EQ(remotes.size(), 1u);
        EXPECT_EQ(remotes[0].ports, (std::vector<int>{8123, 443}));
    }

    TEST(AggregateRemotes, CapsHostsAndNotesOwners)
    {
        std::vector<Socket> sockets;
        for (int i = 0; i < 30; ++i)
        {
            sockets.push_back(Connection("host" + std::to_string(i), 443, true, true, static_cast<uint64_t>(i)));
        }
        sockets.push_back(Connection("host5", 443, true, false, 99));
        const auto remotes = AggregateRemotes(sockets, {{5, "cmd1"}, {99, "cmd1"}}, 24);
        EXPECT_EQ(remotes.size(), 24u);
        EXPECT_EQ(remotes[0].address, "host5");
        EXPECT_EQ(remotes[0].commands, (std::vector<std::string>{"cmd1"}));
        EXPECT_TRUE(remotes[0].incoming);
    }

    TEST(NodePosition, IsStableAndBehindTheObelisk)
    {
        const Vec3 a = NodePosition(Here, "93.184.216.34");
        const Vec3 b = NodePosition(Here, "93.184.216.34");
        EXPECT_FLOAT_EQ(a.x, b.x);
        EXPECT_FLOAT_EQ(a.z, b.z);
        EXPECT_LT(a.z, Here.oz);
        const float distance = std::hypot(a.x - Here.ox, a.z - Here.oz);
        EXPECT_GE(distance, 3);
        EXPECT_LE(distance, 6.4f + 1e-4f);
    }

    TEST(RouteTo, LeavesTheBackThenTurns)
    {
        const Route route = RouteTo(Here, {5, 0, -15});
        EXPECT_FLOAT_EQ(route.sz, Here.oz - 0.9f);
        EXPECT_FLOAT_EQ(route.cx, route.sx);
        EXPECT_FLOAT_EQ(route.cz, -15);
        EXPECT_GT(route.sx, Here.ox);
    }

    TEST(SpawnConnectionPulses, NewHostsGetAPulseOut)
    {
        std::vector<Pulse> pulses;
        SystemSnapshot snapshot;
        snapshot.activeOpens = 1;
        const auto remotes = AggregateRemotes({Connection("new", 443), Connection("old", 443)}, {}, 24);
        SpawnConnectionPulses(pulses, Here, remotes, {"old"}, snapshot, 5, SignalsFor(true), Fixed(0));
        // One route of two legs, to the new host, starting now.
        ASSERT_EQ(pulses.size(), 2u);
        EXPECT_FLOAT_EQ(pulses[0].start, 5);
        const Vec3 node = NodePosition(Here, "new");
        EXPECT_FLOAT_EQ(pulses[1].x1, node.x);
        EXPECT_FLOAT_EQ(pulses[1].z1, node.z);
    }

    TEST(SpawnConnectionPulses, KeepsToABudget)
    {
        std::vector<Pulse> pulses;
        SystemSnapshot snapshot;
        snapshot.activeOpens = 100;
        snapshot.passiveOpens = 100;
        const auto remotes = AggregateRemotes({Connection("a", 443)}, {}, 24);
        SpawnConnectionPulses(pulses, Here, remotes, {"a"}, snapshot, 0, SignalsFor(true), Fixed(0.99));
        // Ten routes of two legs each.
        EXPECT_EQ(pulses.size(), 20u);
    }

    TEST(SpawnConnectionPulses, SparksForFailures)
    {
        std::vector<Pulse> pulses;
        SystemSnapshot snapshot;
        snapshot.attemptFails = 2;
        snapshot.resets = 10;
        SpawnConnectionPulses(pulses, Here, {}, {}, snapshot, 0, SignalsFor(true), Fixed(0.5));
        EXPECT_EQ(pulses.size(), 6u);
        EXPECT_FLOAT_EQ(pulses[1].start, 0.15f);
    }

    TEST(BuildCircuits, DrawsHostsTracesAndPulses)
    {
        LandGeometry out;
        std::vector<Pulse> pulses;
        AddPulse(pulses, 0, 0, 7, 0, 1, {1, 1, 1}, 0.2f);
        const auto remotes = AggregateRemotes({Connection("a", 443), Connection("b", 22, false)}, {}, 24);
        BuildCircuits(Here, remotes, pulses, true, out);
        EXPECT_EQ(out.blocks.size(), 2u);
        // Two legs per host, then the pulse.
        ASSERT_EQ(out.flows.size(), 5u);
        EXPECT_EQ(out.flows[2].params[1], static_cast<float>(FlowKind::Dashes));
        EXPECT_EQ(out.flows[4].params[1], static_cast<float>(FlowKind::Pulse));
        // 7 units at 7 units a second.
        EXPECT_FLOAT_EQ(out.flows[4].params[2], 1);
        EXPECT_EQ(Texts(out), (std::vector<std::string>{"a", "b"}));
        EXPECT_EQ(out.boxes[1].pick.detail, "1 connection, still connecting · port 22");
    }

    TEST(BuildCircuits, LabelsOnlyTheBusiestHosts)
    {
        std::vector<Socket> sockets;
        for (int i = 0; i < 10; ++i)
        {
            sockets.push_back(Connection("h" + std::to_string(i), 443));
        }
        LandGeometry out;
        BuildCircuits(Here, AggregateRemotes(sockets, {}, 24), {}, true, out);
        EXPECT_EQ(out.labels.size(), 6u);
        EXPECT_EQ(out.boxes.size(), 10u);
    }

    TEST(BuildSockets, StandsASignPerPort)
    {
        LandGeometry out;
        BuildSockets(Here, {22, 631, 8123}, true, out);
        ASSERT_EQ(out.labels.size(), 3u);
        EXPECT_EQ(Texts(out), (std::vector<std::string>{"22", "631", "8123"}));
        for (const LandLabel& label : out.labels)
        {
            EXPECT_TRUE(label.standing);
            EXPECT_GT(label.y, 0);
            // In front of the obelisk, facing the world.
            EXPECT_GT(label.z, Here.oz);
        }
        EXPECT_EQ(out.boxes[2].pick.title, "Port 8123");
    }

    TEST(BuildSockets, ShowsAtMostSixteen)
    {
        std::vector<int> ports;
        for (int i = 0; i < 40; ++i)
        {
            ports.push_back(1000 + i);
        }
        LandGeometry out;
        BuildSockets(Here, ports, true, out);
        EXPECT_EQ(out.blocks.size(), 16u);
    }

    TEST(BuildObelisk, StacksARingPerCore)
    {
        SystemSnapshot snapshot;
        snapshot.cores = {0.1f, 0.9f, 0.5f, 0.2f};
        snapshot.cpu = 0.42f;
        snapshot.memUsed = 4e9;
        snapshot.memTotal = 16e9;
        LandGeometry out;
        BuildObelisk(Here, {0.1f, 0.9f, 0.5f, 0.2f}, 0.4f, 0.25f, snapshot, {0.5f, 0.5f, 0.5f}, true, out);
        // Plinth, four rings, cap; the hot core's ring is wider.
        ASSERT_EQ(out.blocks.size(), 6u);
        EXPECT_GT(out.blocks[2].scale[0], out.blocks[1].scale[0]);
        EXPECT_EQ(Texts(out), (std::vector<std::string>{"CPU 40%  ·  memory 25%"}));
        EXPECT_NE(out.boxes[0].pick.detail.find("busiest 90%"), std::string::npos);
    }

    TEST(River, LanesWidenAndFlowWithTraffic)
    {
        EXPECT_FLOAT_EQ(LaneWidth(0), 0.35f);
        EXPECT_FLOAT_EQ(LaneSpeed(1000), 0);
        EXPECT_GT(LaneWidth(10e6), LaneWidth(1e6));
        EXPECT_LE(LaneWidth(1e15), 3.5f);
        EXPECT_GT(LaneSpeed(1e6), 0);
        EXPECT_EQ(RateText(100), "quiet");
        EXPECT_EQ(RateText(2e6), "2.0 MB/s");
    }

    TEST(BuildRiver, LaysTwoLanesOnABed)
    {
        SystemSnapshot snapshot;
        snapshot.rxRate = 2e6;
        LandGeometry out;
        const float back = BuildRiver(Here, {1, 0.35f, 2, 0}, snapshot, 3, true, out);
        ASSERT_EQ(out.flows.size(), 3u);
        EXPECT_EQ(out.flows[1].params[1], static_cast<float>(FlowKind::Water));
        // Upload runs the other way.
        EXPECT_GT(out.flows[2].segment[0], out.flows[2].segment[2]);
        EXPECT_EQ(Texts(out), (std::vector<std::string>{"↓ 2.0 MB/s", "↑ quiet"}));
        EXPECT_LT(back, Here.oz);
        EXPECT_NE(out.boxes[0].pick.detail.find("3 hosts"), std::string::npos);
    }

    TEST(BuildWall, BuildsASectionPerDisk)
    {
        const std::vector<Disk> disks{{"/", 500e9, 400e9, 0}, {"/home", 1e12, 1e11, 5e6}};
        LandGeometry out;
        BuildWall(Here, -30, disks, {0.8f, 0.1f}, {0, 0.1f}, true, out);
        EXPECT_EQ(out.blocks.size(), 4u);
        EXPECT_EQ(Texts(out), (std::vector<std::string>{"/  ·  80% of 500 GB", "/home  ·  10% of 1.0 TB"}));
        // Fuller sections stand taller.
        EXPECT_GT(out.blocks[1].scale[1], out.blocks[3].scale[1]);
        EXPECT_LT(out.blocks[0].position[2], -30);
    }

    TEST(SkyFor, PressureDarkensIt)
    {
        const SkyColors calm = SkyFor(false, 0.2f, 0, 0);
        const SkyColors pressed = SkyFor(false, 0.2f, 0, 1);
        EXPECT_LT(pressed.zenith.x, calm.zenith.x);
        EXPECT_LT(pressed.horizon.x + pressed.horizon.y + pressed.horizon.z, calm.horizon.x + calm.horizon.y + calm.horizon.z);
        const SkyColors full = SkyFor(false, 0.95f, 0, 0);
        EXPECT_NE(full.horizon.y, calm.horizon.y);
    }

    TEST(CommandStatusText, SaysHowItIsGoing)
    {
        CommandState state;
        EXPECT_EQ(CommandStatusText(state, 0, 0), "starting…");
        state.status = CommandState::Status::Running;
        state.startedAt = 0;
        state.memoryBytes = 1.2e9;
        state.cpuPercent = 43;
        EXPECT_EQ(CommandStatusText(state, 2, 180'000'000), "running 3m · 1.2 GB · 45% CPU · 2 connections");
        EXPECT_EQ(CommandStatusText(state, 1, 5'000'000), "running 5s · 1.2 GB · 45% CPU · 1 connection");
        state.status = CommandState::Status::Exited;
        state.exitCode = 0;
        EXPECT_EQ(CommandStatusText(state, 0, 0), "done");
        state.exitCode = 2;
        EXPECT_EQ(CommandStatusText(state, 0, 0), "failed (2)");
        state.status = CommandState::Status::Closed;
        EXPECT_EQ(CommandStatusText(state, 0, 0), "closed");
    }

    TEST(BuildCommandGauges, ShowsGaugesAndAHeartbeatWhileRunning)
    {
        LandCommand command;
        command.mark = {"7", 3, 4};
        command.state.unit = "gibson-cmd-7-1";
        command.state.status = CommandState::Status::Running;
        command.memory = 0.5f;
        command.cpu = 0.3f;
        LandGeometry out;
        BuildCommandGauges(Here, {command}, {}, 16e9, 10, 0, true, out);
        // Memory, CPU, heartbeat plate.
        ASSERT_EQ(out.blocks.size(), 3u);
        EXPECT_FLOAT_EQ(out.blocks[0].position[0], 3.72f);
        EXPECT_EQ(out.labels.size(), 1u);
    }

    TEST(BuildCommandGauges, NeverRunCommandsShowNothing)
    {
        LandCommand command;
        command.mark = {"7", 3, 4};
        LandGeometry out;
        BuildCommandGauges(Here, {command}, {}, 16e9, 10, 0, true, out);
        EXPECT_TRUE(out.blocks.empty());
        EXPECT_TRUE(out.labels.empty());
    }

    TEST(BuildCommandGauges, TracesTheHostsItTalksTo)
    {
        LandCommand command;
        command.mark = {"7", 3, 4};
        const auto remotes = AggregateRemotes({Connection("a", 443, true, true, 1), Connection("b", 443, true, true, 2)}, {{1, "7"}}, 24);
        LandGeometry out;
        BuildCommandGauges(Here, {command}, remotes, 16e9, 10, 0, true, out);
        EXPECT_EQ(out.flows.size(), 2u);
    }

    TEST(SpawnCommandPulses, PulsesWhenConnectionsGrow)
    {
        std::vector<LandCommand> commands(1);
        commands[0].mark = {"7", 3, 4};
        const auto remotes = AggregateRemotes({Connection("a", 443, true, true, 1)}, {{1, "7"}}, 24);
        std::vector<Pulse> pulses;
        SpawnCommandPulses(pulses, commands, Here, remotes, 0, true);
        EXPECT_EQ(pulses.size(), 2u);
        EXPECT_EQ(commands[0].connections, 1);
        // Nothing new, no pulse.
        SpawnCommandPulses(pulses, commands, Here, remotes, 1, true);
        EXPECT_EQ(pulses.size(), 2u);
    }

    TEST(QuadsForLabels, SplitsFloorTextFromSigns)
    {
        const std::vector<LandLabel> labels{{"flat", 1, 2, 0.5f, {1, 0, 0}, 1}, {"8080", 3, 4, 0.4f, {0, 1, 0}, 0.5f, true, 0.36f}};
        const std::vector<AtlasRect> rects{{0, 0, 100, 50}, {0, 50, 40, 20}};
        const LabelQuads quads = QuadsForLabels(labels, rects, 200, 100);
        ASSERT_EQ(quads.flat.size(), 1u);
        ASSERT_EQ(quads.signs.size(), 1u);
        // Width keeps the text's aspect: 0.5 high, twice as wide.
        EXPECT_FLOAT_EQ(quads.flat[0].axisU[0], 0.5f);
        EXPECT_FLOAT_EQ(quads.flat[0].uv[2], 0.5f);
        EXPECT_FLOAT_EQ(quads.signs[0].width, 0.8f);
        EXPECT_FLOAT_EQ(quads.signs[0].base.y, 0.36f);
        EXPECT_FLOAT_EQ(quads.signs[0].uv[1], 0.5f);
        EXPECT_FLOAT_EQ(quads.signs[0].color[3], 0.5f);
    }

    TEST(PickBox, FindsTheNearestHit)
    {
        const std::vector<LandBox> boxes{{{-1, 0, -1}, {1, 1, 1}, {"far", "", {}}}, {{-1, 0, 4}, {1, 1, 6}, {"near", "", {}}}};
        const auto pick = PickBox(boxes, {{0, 0.5f, 20}, {0, 0, -1}});
        ASSERT_TRUE(pick);
        EXPECT_EQ(pick->title, "near");
        EXPECT_FALSE(PickBox(boxes, {{10, 0.5f, 20}, {0, 0, -1}}));
    }

    TEST(Landscape, BuildsNothingUntilItHasAnArea)
    {
        Landscape landscape;
        landscape.SetSnapshot({}, 0);
        EXPECT_TRUE(landscape.Geometry().blocks.empty());
    }

    TEST(Landscape, BuildsTheMachineAroundTheWorld)
    {
        Landscape landscape;
        landscape.SetRandom(Fixed(0.3));
        Layout layout;
        layout.width = 10;
        layout.depth = 6;
        landscape.SetArea(&layout);
        SystemSnapshot snapshot;
        snapshot.cores = {0.5f, 0.5f};
        snapshot.listening = {22, 8123};
        snapshot.sockets = {Connection("a", 443)};
        snapshot.disks = {{"/", 100e9, 50e9, 0}};
        landscape.SetSnapshot(snapshot, 0);
        const std::vector<std::string> texts = Texts(landscape.Geometry());
        EXPECT_TRUE(Has(texts, "22"));
        EXPECT_TRUE(Has(texts, "8123"));
        EXPECT_TRUE(Has(texts, "a"));
        EXPECT_TRUE(Has(texts, "/  ·  50% of 100 GB"));
        EXPECT_FALSE(landscape.Geometry().boxes.empty());
    }

    TEST(Landscape, AQuietSystemNeedsNoFrames)
    {
        Landscape landscape;
        Layout layout;
        landscape.SetArea(&layout);
        landscape.SetSnapshot({}, 0);
        GlRenderer sink;
        landscape.Step(0, sink);
        EXPECT_FALSE(landscape.NeedsFrames(0));
        // The same snapshot again changes nothing visible.
        landscape.SetSnapshot({}, 1);
        EXPECT_FALSE(landscape.NeedsFrames(1));
    }

    TEST(Landscape, TrafficMakesTheRiverFlow)
    {
        Landscape landscape;
        Layout layout;
        landscape.SetArea(&layout);
        SystemSnapshot snapshot;
        snapshot.rxRate = 5e6;
        landscape.SetSnapshot(snapshot, 0);
        GlRenderer sink;
        landscape.Step(0, sink);
        EXPECT_TRUE(landscape.NeedsFrames(0));
        EXPECT_EQ(landscape.FrameIntervalMs(0), 33u);
    }

    TEST(Landscape, NewHostsSendPulsesFromTheSecondSample)
    {
        Landscape landscape;
        landscape.SetRandom(Fixed(0));
        Layout layout;
        landscape.SetArea(&layout);
        landscape.SetSnapshot({}, 0);
        SystemSnapshot snapshot;
        snapshot.sockets = {Connection("new", 443)};
        snapshot.activeOpens = 1;
        landscape.SetSnapshot(snapshot, 1);
        const auto& flows = landscape.Geometry().flows;
        const auto pulses = std::count_if(flows.begin(), flows.end(),
            [](const FlowInstance& flow) { return flow.params[1] == static_cast<float>(FlowKind::Pulse); });
        EXPECT_EQ(pulses, 2);
    }
}
