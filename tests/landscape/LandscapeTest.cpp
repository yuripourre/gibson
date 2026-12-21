#include "Apps.h"
#include "Circuits.h"
#include "ContainerYard.h"
#include "Landscape.h"
#include "MemoryTank.h"
#include "Obelisk.h"
#include "River.h"
#include "Sky.h"
#include "Station.h"
#include "Wall.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>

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

        // Each leg runs on half its width past the turn and the next starts
        // half its width after it: both point back to the same corner.
        void ExpectFlowChain(const std::vector<FlowInstance>& flows, size_t begin, size_t count)
        {
            const auto direction = [](const FlowInstance& flow) {
                const float dx = flow.segment[2] - flow.segment[0], dz = flow.segment[3] - flow.segment[1];
                const float length = std::hypot(dx, dz);
                return std::pair{dx / length, dz / length};
            };
            for (size_t i = begin + 1; i < begin + count; ++i)
            {
                const FlowInstance& in = flows[i - 1];
                const FlowInstance& out = flows[i];
                const float half = in.params[0] / 2;
                const auto [ix, iz] = direction(in);
                const auto [ox, oz] = direction(out);
                EXPECT_NEAR(in.segment[2] - ix * half, out.segment[0] - ox * half, 1e-4f);
                EXPECT_NEAR(in.segment[3] - iz * half, out.segment[1] - oz * half, 1e-4f);
            }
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

    TEST(AggregateRemotes, CountsConnectionsByPortAndDirection)
    {
        std::vector<Socket> sockets = {Connection("a", 22), Connection("a", 22), Connection("a", 80, false)};
        Socket in = Connection("a", 51000, true, false);
        in.localPort = 8123;
        sockets.push_back(in);
        const auto remotes = AggregateRemotes(sockets, {}, 24);
        ASSERT_EQ(remotes.size(), 1u);
        ASSERT_EQ(remotes[0].flows.size(), 3u);
        const auto flowOf = [&](int port, bool outgoing) {
            for (const RemoteFlow& flow : remotes[0].flows)
            {
                if (flow.port == port && flow.outgoing == outgoing)
                {
                    return flow;
                }
            }
            return RemoteFlow{-1, false, 0, 0};
        };
        EXPECT_EQ(flowOf(22, true).count, 2);
        EXPECT_EQ(flowOf(22, true).established, 2);
        EXPECT_EQ(flowOf(80, true).established, 0);
        EXPECT_EQ(flowOf(8123, false).count, 1);
    }

    TEST(FlowPaths, AnOutgoingFlowEndsAtThePortsPlateAndAnUnknownOneAtThePlug)
    {
        const District district{0, -10, 20};
        PeerPlates peer;
        peer.startX = 1.0f;
        peer.turn = 3.0f;
        peer.plates = {{22, {4.0f, 0, 6.0f}}};
        peer.plug = {-2.0f, 0, 6.0f};
        Remote remote;
        remote.address = "a";
        remote.flows = {{22, true, 1, 1}, {9999, true, 1, 1}};
        const auto paths = FlowPaths(district, {remote}, {{"a", peer}}, {});
        const WirePath& ssh = paths.at(FlowKey("a", remote.flows[0]));
        const WirePath& other = paths.at(FlowKey("a", remote.flows[1]));
        EXPECT_FLOAT_EQ(ssh.points.back().x, 4.0f);
        EXPECT_FLOAT_EQ(ssh.points.back().z, 6.0f);
        EXPECT_FLOAT_EQ(other.points.back().x, -2.0f);
        EXPECT_FLOAT_EQ(other.points.back().z, 6.0f);
        EXPECT_FLOAT_EQ(ssh.points.front().x, 1.0f);
        // Every leg is horizontal or vertical.
        for (size_t i = 1; i < ssh.points.size(); ++i)
        {
            EXPECT_TRUE(ssh.points[i].x == ssh.points[i - 1].x || ssh.points[i].z == ssh.points[i - 1].z);
        }
    }

    TEST(FlowPaths, AnIncomingFlowStartsAtOurPlateAndEndsAtThePeer)
    {
        const District district{0, -10, 20};
        PeerPlates peer;
        peer.turn = 3.0f;
        peer.plug = {-2.0f, 0, 6.0f};
        Remote remote;
        remote.address = "a";
        remote.flows = {{8123, false, 1, 1}};
        const auto paths = FlowPaths(district, {remote}, {{"a", peer}}, {{8123, {-1.5f, 0, -8.0f}}});
        const WirePath& path = paths.at(FlowKey("a", remote.flows[0]));
        EXPECT_FLOAT_EQ(path.points.front().x, -1.5f);
        EXPECT_FLOAT_EQ(path.points.front().z, -8.0f);
        EXPECT_FLOAT_EQ(path.points.back().x, -2.0f);
        EXPECT_FLOAT_EQ(path.points.back().z, 6.0f);
        EXPECT_NE(FlowKey("a", {8123, false, 0, 0}), FlowKey("a", {8123, true, 0, 0}));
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
        // Clear of the pad behind which it stands.
        EXPECT_LT(a.z, Here.oz - LocalScale().padDepth / 2);
    }

    TEST(WireEnds, GivesEveryHostACellOfItsOwn)
    {
        std::vector<Remote> remotes;
        for (int i = 0; i < 24; ++i)
        {
            Remote remote;
            remote.address = "10.0.0." + std::to_string(i);
            remotes.push_back(remote);
        }
        const std::map<std::string, Vec3> ends = WireEnds(Here, remotes, {{"10.0.0.3", {1, 0, -40}}});
        ASSERT_EQ(ends.size(), remotes.size());
        EXPECT_FLOAT_EQ(ends.at("10.0.0.3").z, -40);
        std::set<std::pair<float, float>> cells;
        for (const auto& [address, place] : ends)
        {
            cells.insert({place.x, place.z});
        }
        EXPECT_EQ(cells.size(), ends.size());
        // A lone host stands in the cell it asks for.
        const Remote& lone = remotes[5];
        EXPECT_FLOAT_EQ(WireEnds(Here, {lone}, {}).at(lone.address).x, NodePosition(Here, lone.address).x);
    }

    TEST(ObeliskWirePath, LeavesTheBackThenTurns)
    {
        const Vec3 node{5, 0, -15};
        const WirePath path = ObeliskWirePath(Here, "93.184.216.34", node);
        ASSERT_EQ(path.points.size(), 3u);
        EXPECT_FLOAT_EQ(path.points[0].z, Here.oz - 0.9f);
        EXPECT_FLOAT_EQ(path.points[1].x, path.points[0].x);
        EXPECT_FLOAT_EQ(path.points[1].z, node.z);
        EXPECT_FLOAT_EQ(path.points[2].x, node.x);
        EXPECT_FLOAT_EQ(path.points[2].z, node.z);
    }

    TEST(RouteTo, MatchesObeliskWirePath)
    {
        const Vec3 node{5, 0, -15};
        const Route route = RouteTo(Here, node);
        const WirePath path = ObeliskWirePath(Here, std::to_string(node.x) + "," + std::to_string(node.z), node);
        EXPECT_FLOAT_EQ(route.sx, path.points[0].x);
        EXPECT_FLOAT_EQ(route.sz, path.points[0].z);
        EXPECT_FLOAT_EQ(route.cx, path.points[1].x);
        EXPECT_FLOAT_EQ(route.cz, path.points[1].z);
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

    TEST(BuildCircuits, APeerWithABusHasThatOneWireAndItsPulsesRunAlongIt)
    {
        const std::map<std::string, Vec3> anchors{{"a", {5, 0, -40}}};
        // The bus: out the back of the pad, across, and up to the island's door: two turns.
        const WirePath bus{{{1, 0, -3}, {1, 0, -20}, {5, 0, -20}, {5, 0, -37}}};
        const std::map<std::string, WirePath> paths{{"a", bus}};
        const auto remotes = AggregateRemotes({Connection("a", 443)}, {}, 24);

        // No second trace to the island: the bus is its wire.
        LandGeometry out;
        BuildCircuits(Here, remotes, {}, true, out, anchors, {}, paths);
        EXPECT_TRUE(out.flows.empty());

        // New traffic out runs the bus from the pad to the door, leg after leg with no gap, and back the other way.
        std::vector<Pulse> pulses;
        SystemSnapshot snapshot;
        snapshot.activeOpens = 1;
        SpawnConnectionPulses(pulses, Here, remotes, {}, snapshot, 5, SignalsFor(true), Fixed(0), anchors, {}, paths);
        ASSERT_EQ(pulses.size(), 3u);
        for (size_t i = 0; i < pulses.size(); ++i)
        {
            EXPECT_FLOAT_EQ(pulses[i].x0, bus.points[i].x);
            EXPECT_FLOAT_EQ(pulses[i].z0, bus.points[i].z);
            EXPECT_FLOAT_EQ(pulses[i].x1, bus.points[i + 1].x);
            EXPECT_FLOAT_EQ(pulses[i].z1, bus.points[i + 1].z);
            if (i > 0)
            {
                EXPECT_FLOAT_EQ(pulses[i].start, pulses[i - 1].start + pulses[i - 1].duration);
            }
        }
        std::vector<Pulse> back;
        AddWirePathPulse(back, bus, false, 0, Vec3{1, 1, 1});
        ASSERT_EQ(back.size(), 3u);
        EXPECT_FLOAT_EQ(back[0].x0, 5);
        EXPECT_FLOAT_EQ(back[0].z0, -37);
        EXPECT_FLOAT_EQ(back[2].x1, 1);
        EXPECT_FLOAT_EQ(back[2].z1, -3);
    }

    TEST(BuildCircuits, WiresEndAtAPeersIslandWithoutANodeOfTheirOwn)
    {
        const std::map<std::string, Vec3> anchors{{"a", {5, 0, -40}}};
        EXPECT_FLOAT_EQ(RemoteNodePosition(Here, "a", anchors).z, -40);
        EXPECT_FLOAT_EQ(RemoteNodePosition(Here, "b", anchors).z, NodePosition(Here, "b").z);

        const auto remotes = AggregateRemotes({Connection("a", 443), Connection("b", 443)}, {}, 24);
        LandGeometry out;
        BuildCircuits(Here, remotes, {}, true, out, anchors);
        // Two legs for each host, but only the other host stands as a node.
        EXPECT_EQ(out.flows.size(), 4u);
        ExpectFlowChain(out.flows, 0, 2);
        ExpectFlowChain(out.flows, 2, 2);
        EXPECT_FLOAT_EQ(out.flows[1].segment[2], anchors.at("a").x);
        EXPECT_FLOAT_EQ(out.flows[1].segment[3], anchors.at("a").z);
        EXPECT_EQ(out.blocks.size(), 1u);
        EXPECT_EQ(out.boxes.size(), 1u);
        EXPECT_EQ(Texts(out), (std::vector<std::string>{"b"}));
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

    TEST(BuildCircuits, DrawsFromAnAppAndWearsItsIcon)
    {
        std::map<std::string, AppWireOrigin> origins{{"Terminal", {Vec3{5, 0, -12}, "claude", "", "org.gnome.Terminal"}}};
        Remote remote;
        remote.address = "93.184.216.34";
        remote.count = 1;
        remote.established = 1;
        remote.ports = {443};
        remote.appCounts["Terminal"] = 1;
        LandGeometry out;
        BuildCircuits(Here, {remote}, {}, true, out, {}, origins);
        const Vec3 node = NodePosition(Here, remote.address);
        ASSERT_EQ(out.flows.size(), 3u);
        ExpectFlowChain(out.flows, 0, 3);
        EXPECT_FLOAT_EQ(out.flows[0].segment[0], origins.at("Terminal").place.x);
        EXPECT_FLOAT_EQ(out.flows[0].segment[1], origins.at("Terminal").place.z);
        EXPECT_FLOAT_EQ(out.flows[2].segment[2], node.x);
        EXPECT_FLOAT_EQ(out.flows[2].segment[3], node.z);
        EXPECT_EQ(out.icons.size(), 1u);
        EXPECT_EQ(out.icons[0].appId, "claude");
    }

    TEST(BuildCircuits, TwoAppsShareAHostWithoutAnIcon)
    {
        std::map<std::string, AppWireOrigin> origins{{"Firefox", {Vec3{4, 0, -12}, "firefox", "", ""}},
            {"Terminal", {Vec3{5, 0, -12}, "claude", "", ""}}};
        Remote remote;
        remote.address = "a";
        remote.count = 2;
        remote.established = 2;
        remote.ports = {443};
        remote.appCounts["Firefox"] = 1;
        remote.appCounts["Terminal"] = 1;
        LandGeometry out;
        BuildCircuits(Here, {remote}, {}, true, out, {}, origins);
        EXPECT_EQ(out.flows.size(), 6u);
        ExpectFlowChain(out.flows, 0, 3);
        ExpectFlowChain(out.flows, 3, 3);
        EXPECT_TRUE(out.icons.empty());
    }

    TEST(BuildCircuits, UnownedHostsStillLeaveTheObelisk)
    {
        Remote remote;
        remote.address = "a";
        remote.count = 1;
        remote.established = 1;
        remote.unattributed = 1;
        remote.ports = {443};
        LandGeometry out;
        BuildCircuits(Here, {remote}, {}, true, out);
        ASSERT_EQ(out.flows.size(), 2u);
        EXPECT_FLOAT_EQ(out.flows[0].segment[1], Here.oz - 0.9f);
    }

    TEST(BuildSockets, PaintsEachNumberOnItsPlate)
    {
        LandGeometry out;
        BuildSockets(Here, {"22", "", "631", "8123"}, {}, true, out);
        ASSERT_EQ(out.labels.size(), 3u);
        EXPECT_EQ(Texts(out), (std::vector<std::string>{"22", "631", "8123"}));
        // A post and a plate each.
        ASSERT_EQ(out.blocks.size(), 6u);
        for (size_t i = 0; i < out.labels.size(); ++i)
        {
            const LandLabel& label = out.labels[i];
            const BlockInstance& plate = out.blocks[2 * i + 1];
            EXPECT_TRUE(label.upright);
            // On the plate's face toward the world, at its height.
            EXPECT_FLOAT_EQ(label.x, plate.position[0]);
            EXPECT_GT(label.z, plate.position[2] + plate.scale[2] / 2);
            EXPECT_GT(label.y, plate.position[1]);
            EXPECT_LT(label.y, plate.position[1] + plate.scale[1]);
            // In front of the obelisk.
            EXPECT_GT(label.z, Here.oz);
        }
        EXPECT_EQ(out.boxes[2].pick.title, "Port 8123");
    }

    TEST(BuildSockets, APortKeepsItsPlace)
    {
        LandGeometry before, after;
        BuildSockets(Here, {"22", "631"}, {}, true, before);
        BuildSockets(Here, {"", "631", "8080"}, {}, true, after);
        EXPECT_FLOAT_EQ(before.labels[1].x, after.labels[0].x);
        EXPECT_FLOAT_EQ(before.labels[1].z, after.labels[0].z);
    }

    TEST(BuildSockets, ShowsAtMostSixteen)
    {
        std::vector<std::string> ports;
        for (int i = 0; i < 40; ++i)
        {
            ports.push_back(std::to_string(1000 + i));
        }
        LandGeometry out;
        BuildSockets(Here, ports, {}, true, out);
        EXPECT_EQ(out.labels.size(), 16u);
    }

    TEST(BuildObelisk, StandsAPillarPerCore)
    {
        SystemSnapshot snapshot;
        snapshot.cores = {0.1f, 0.9f, 0.5f, 0.2f};
        snapshot.cpu = 0.42f;
        snapshot.memUsed = 4e9;
        snapshot.memTotal = 16e9;
        LandGeometry out;
        BuildObelisk(Here, {{0.1f, 0.9f, 0.5f, 0.2f}, 0.4f}, snapshot, true, out);
        // Pad, four steps of the pyramid, four pillars, then the deck; the busy core's stands taller.
        ASSERT_EQ(out.blocks.size(), 10u);
        for (size_t step = 2; step < 5; ++step)
        {
            EXPECT_LT(out.blocks[step].scale[0], out.blocks[step - 1].scale[0]);
            EXPECT_GT(out.blocks[step].position[1], out.blocks[step - 1].position[1]);
        }
        EXPECT_GT(out.blocks[6].scale[1], out.blocks[5].scale[1]);
        // Apart from each other and from the pyramid.
        for (size_t i = 5; i < 9; ++i)
        {
            const float dx = out.blocks[i].position[0] - Here.ox;
            const float dz = out.blocks[i].position[2] - (Here.oz + LocalScale().pieceZ);
            EXPECT_GT(std::hypot(dx, dz), 1);
        }
        // All stand beside or behind the pyramid, leaving its front clear.
        for (size_t i = 5; i < 9; ++i)
        {
            EXPECT_LT(out.blocks[i].position[2], Here.oz + LocalScale().pieceZ + 0.5f);
        }
        // CPU alone: memory has its own tank.
        EXPECT_EQ(Texts(out), (std::vector<std::string>{"CPU 40%"}));
        ASSERT_EQ(out.boxes.size(), 6u);
        EXPECT_EQ(out.boxes[1].pick.title, "Core 1");
        EXPECT_EQ(out.boxes[1].pick.detail, "90% busy");
        EXPECT_EQ(out.boxes[4].pick.title, "CPU");
        EXPECT_NE(out.boxes[4].pick.detail.find("busiest 90%"), std::string::npos);
        EXPECT_EQ(out.boxes[4].pick.detail.find("emory"), std::string::npos);
    }

    TEST(BuildObelisk, ManyCoresStandOnTwoRings)
    {
        const std::vector<float> cores(32, 0.5f);
        SystemSnapshot snapshot;
        snapshot.cores = cores;
        LandGeometry out;
        BuildObelisk(Here, {cores, 0.5f}, snapshot, true, out);
        ASSERT_EQ(out.blocks.size(), 38u);
        const float pz = Here.oz + LocalScale().pieceZ;
        const float outer = std::hypot(out.blocks[5].position[0] - Here.ox, out.blocks[5].position[2] - pz);
        const float inner = std::hypot(out.blocks[6].position[0] - Here.ox, out.blocks[6].position[2] - pz);
        EXPECT_GT(outer, inner + 0.3f);
        // The inner ring clears the pyramid's base.
        EXPECT_GT(inner - out.blocks[6].scale[0] / 2, out.blocks[1].scale[0] / 2);
    }

    TEST(BuildObelisk, ShowsHeatThrottlingAndStalls)
    {
        SystemSnapshot snapshot;
        snapshot.cores = {0.1f};
        snapshot.packageTemp = 91.4;
        snapshot.throttling = true;
        LandGeometry calm, hot;
        BuildObelisk(Here, {{0.1f}, 0.1f}, snapshot, true, calm);
        BuildObelisk(Here, {{0.1f}, 0.1f, 90, StallLevel(25)}, snapshot, true, hot);
        // The plinth and every step change; the pillar does not.
        for (int part = 0; part < 5; ++part)
        {
            EXPECT_NE(calm.blocks[part].color[0], hot.blocks[part].color[0]) << part;
        }
        EXPECT_FLOAT_EQ(calm.blocks[5].color[0], hot.blocks[5].color[0]);
        EXPECT_TRUE(calm.flows.empty());
        EXPECT_TRUE(hot.flows.empty());
        EXPECT_EQ(Texts(hot), (std::vector<std::string>{"CPU 10%  ·  90 °C"}));
        EXPECT_NE(hot.boxes.back().pick.detail.find("91 °C, throttling"), std::string::npos);
        EXPECT_NE(hot.boxes.back().pick.detail.find("Stalled waiting for CPU"), std::string::npos);
        EXPECT_FLOAT_EQ(HeatOf(30), 0);
        EXPECT_FLOAT_EQ(HeatOf(120), 1);
        EXPECT_FLOAT_EQ(StallLevel(0.5), 0);
        EXPECT_GT(StallLevel(10), 0.5f);
        EXPECT_FLOAT_EQ(StallLevel(30), 1);
    }

    TEST(BuildMemory, StandsApartWithItsOwnCard)
    {
        SystemSnapshot snapshot;
        snapshot.memUsed = 12e9;
        snapshot.memTotal = 16e9;
        snapshot.swapUsed = 1e9;
        snapshot.swapTotal = 8e9;
        snapshot.memPressure = 7;
        LandGeometry low, high;
        BuildMemory(Here, {0.25f, 0.125f, 0}, snapshot, true, low);
        BuildMemory(Here, {0.95f, 0.125f, 2}, snapshot, true, high);
        // Memory and swap tanks, left of the obelisk on the station pad, fuller and redder.
        constexpr size_t TankBlocks = 6;
        ASSERT_EQ(low.blocks.size(), 2 * TankBlocks);
        EXPECT_LT(low.blocks[0].position[0], Here.ox - 1.5f);
        EXPECT_GT(high.blocks[1].scale[1], low.blocks[1].scale[1]);
        EXPECT_NE(high.blocks[1].color[0], low.blocks[1].color[0]);
        EXPECT_EQ(Texts(low), (std::vector<std::string>{"ram 25%", "swap 13%"}));
        EXPECT_EQ(Texts(high), (std::vector<std::string>{"ram 95%", "2 processes killed for memory", "swap 13%"}));
        EXPECT_FLOAT_EQ(high.labels[1].color.x, TextColorsFor(true).alert.x);
        ASSERT_EQ(high.boxes.size(), 2u);
        EXPECT_EQ(high.boxes[0].pick.title, "Memory");
        EXPECT_EQ(high.boxes[0].pick.detail,
            "12 GB of 16 GB in use\nStalled waiting for memory 7% of the time\n2 processes killed for memory in the last hour");
        // Swap stands beside it, further out, with its own card, and is left out without swap.
        EXPECT_LT(high.blocks[TankBlocks].position[0], high.blocks[0].position[0]);
        EXPECT_EQ(high.boxes[1].pick.title, "Swap");
        EXPECT_EQ(high.boxes[1].pick.detail, "1.0 GB of 8.0 GB in use");
        snapshot.swapTotal = 0;
        LandGeometry none;
        BuildMemory(Here, {0.25f, 0, 0}, snapshot, true, none);
        EXPECT_EQ(none.blocks.size(), TankBlocks);
    }

    TEST(BuildSockets, ExposedPortsAreAmber)
    {
        LandGeometry out;
        BuildSockets(Here, {"53", "8080"}, {"8080"}, true, out);
        const TextColors& text = TextColorsFor(true);
        EXPECT_FLOAT_EQ(out.labels[0].color.x, text.ok.x);
        EXPECT_FLOAT_EQ(out.labels[1].color.x, text.warn.x);
        // The lit bar under the plate says the same.
        EXPECT_FLOAT_EQ(out.blocks[2].color[0], text.warn.x);
        EXPECT_NE(out.boxes[1].pick.detail.find("other machines"), std::string::npos);
        EXPECT_NE(out.boxes[0].pick.detail.find("this machine only"), std::string::npos);
    }

    TEST(BuildSockets, SaysWhoListens)
    {
        LandGeometry out;
        BuildSockets(Here, {"53", "8000", "9000"}, {}, true, out, nullptr, {{"53", {{}, "systemd-resolve"}}, {"8000", {"python3", {}}}});
        ASSERT_EQ(out.boxes.size(), 3u);
        EXPECT_EQ(out.boxes[0].pick.title, "Port 53");
        EXPECT_NE(out.boxes[0].pick.detail.find("\nOpened by a program running as systemd-resolve"), std::string::npos);
        EXPECT_NE(out.boxes[1].pick.detail.find("\nOpened by python3"), std::string::npos);
        EXPECT_EQ(out.boxes[2].pick.detail.find("Opened by"), std::string::npos);
        EXPECT_TRUE(HolderText({}).empty());
    }

    TEST(BuildSockets, APortWearsTheIconOfTheProcessThatOpenedIt)
    {
        LandGeometry out;
        BuildSockets(Here, {"53", "41389"}, {}, true, out, nullptr, {{"53", {{}, "systemd-resolve"}}, {"41389", {"claude", {}}}});
        // Only a process has an icon to go by, in its own colors.
        ASSERT_EQ(out.icons.size(), 1u);
        EXPECT_EQ(out.icons[0].appId, "claude");
        EXPECT_FALSE(out.icons[0].silhouette);
        EXPECT_FLOAT_EQ(out.icons[0].x, out.labels[1].x);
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
        // The rates stand just past the far lane's water, quiet or in flood, inside the bed
        // and clear of the near bank's posts, devices and masts.
        for (const float rate : {0.0, 1e12})
        {
            LandGeometry river;
            BuildRiver(Here, {LaneWidth(rate), LaneWidth(rate), 0, 0}, snapshot, 0, true, river);
            const float upOuter = river.flows[2].segment[1] - river.flows[2].params[0] / 2;
            for (const LandLabel& label : river.labels)
            {
                EXPECT_LT(label.z, upOuter) << rate;
                EXPECT_GT(label.z, upOuter - 0.5f) << rate;
                EXPECT_GT(label.z, RiverFarEdge(Here)) << rate;
            }
        }
        EXPECT_LT(back, Here.oz);
        EXPECT_FLOAT_EQ(back, RiverFarEdge(Here));
        EXPECT_NE(out.boxes[0].pick.detail.find("3 hosts"), std::string::npos);
    }

    TEST(BuildRiver, TrafficNeverMovesTheBanks)
    {
        LandGeometry quiet, flood;
        const float quietBack = BuildRiver(Here, {LaneWidth(0), LaneWidth(0), 0, 0}, {}, 0, true, quiet);
        const float floodBack = BuildRiver(Here, {LaneWidth(1e12), LaneWidth(1e12), 9, 9}, {}, 0, true, flood);
        EXPECT_FLOAT_EQ(quietBack, floodBack);
        EXPECT_FLOAT_EQ(quiet.flows[0].params[0], flood.flows[0].params[0]);
        // The rates follow the far lane out as it widens, but stay inside the channel.
        EXPECT_LT(flood.labels[0].z, quiet.labels[0].z);
        EXPECT_GT(flood.labels[0].z, quietBack);
        // The lanes in flood still fit the channel.
        const float bank = flood.flows[0].segment[1] + flood.flows[0].params[0] / 2;
        EXPECT_LE(flood.flows[1].segment[1] + flood.flows[1].params[0] / 2, bank);
    }

    TEST(BuildRiver, RetransmissionsMuddyTheWater)
    {
        SystemSnapshot snapshot;
        snapshot.retransmit = 0.2f;
        snapshot.links = {{"eth0", true, false, 2, 1}};
        LandGeometry clear, muddy;
        BuildRiver(Here, {1, 1, 2, 2, 0}, snapshot, 0, true, clear);
        BuildRiver(Here, {1, 1, 2, 2, RetransmitStrain(snapshot.retransmit)}, snapshot, 0, true, muddy);
        EXPECT_FLOAT_EQ(muddy.flows[1].color[0], SignalsFor(true).warn.x);
        EXPECT_NE(clear.flows[1].color[0], muddy.flows[1].color[0]);
        EXPECT_NE(muddy.boxes[0].pick.detail.find("Retransmitting 20% · 2 errors, 1 drops"), std::string::npos);
        EXPECT_FLOAT_EQ(RetransmitStrain(0.005f), 0);
        EXPECT_FLOAT_EQ(RetransmitStrain(0.5f), 1);
    }

    TEST(BuildLinks, LightsAPostPerInterface)
    {
        const std::vector<NetLink> links{{"eth0", true, false, 0, 0}, {"wg0", true, true, 0, 0}, {"wlan0", false, false, 0, 0}};
        LandGeometry out;
        BuildLinks(Here, {"wlan0", "", "eth0", "wg0", "gone"}, links, true, out);
        const Signals& signals = SignalsFor(true);
        ASSERT_EQ(out.blocks.size(), 6u);
        EXPECT_EQ(Texts(out), (std::vector<std::string>{"wlan0", "eth0", "wg0"}));
        // Down, up, VPN up.
        EXPECT_FLOAT_EQ(out.blocks[1].color[0], signals.stone.x);
        EXPECT_FLOAT_EQ(out.blocks[3].color[0], signals.ok.x);
        EXPECT_FLOAT_EQ(out.blocks[5].color[0], signals.up.x);
        // On the near bank, in their places.
        EXPECT_LT(out.blocks[0].position[0], out.blocks[2].position[0]);
        EXPECT_LT(out.blocks[0].position[2], Here.oz - 5);
        EXPECT_EQ(out.boxes[2].pick.detail.substr(0, 9), "Up · VPN");
    }

    TEST(BuildApps, StandsAColumnPerWindowAndFocusesItOnClick)
    {
        std::vector<LandApp> apps(3);
        apps[0] = {"Terminal", 1.0f, 0, {"Terminal", 2e8, 0, 3, "org.gnome.Terminal"}, "", 11};
        apps[1] = {"Terminal", 1.0f, 0, {"Terminal", 2e8, 0, 3, "org.gnome.Terminal"}, "", 13};
        apps[2] = {"pipewire", 0.5f, 0, {"pipewire", 2e7, 0, 3, ""}, "", 0};
        const std::vector<OpenWindow> windows{{11, "~/git", "org.gnome.Terminal", true, false}, {12, "Notes", "org.gnome.TextEditor", false, false},
            {13, "build", "org.gnome.Terminal", false, true}};
        LandGeometry out;
        BuildApps(Here, apps, windows, true, out);
        // Two terminals, each a building, its plate and a cap; pipewire's building and plate alone.
        ASSERT_EQ(out.blocks.size(), 8u);
        // Side by side, not stacked: the second place is behind the first.
        EXPECT_NE(out.blocks[0].position[2], out.blocks[3].position[2]);
        EXPECT_FLOAT_EQ(out.blocks[0].position[0], out.blocks[3].position[0]);
        // The focused window is lit, the minimized one dim.
        EXPECT_FLOAT_EQ(out.blocks[2].color[0], SignalsFor(true).ok.x);
        EXPECT_FLOAT_EQ(out.blocks[5].color[0], SignalsFor(true).stone.x);
        ASSERT_EQ(out.boxes.size(), 3u);
        EXPECT_EQ(out.boxes[0].pick.title, "~/git");
        EXPECT_EQ(out.boxes[0].pick.windowId, 11u);
        EXPECT_NE(out.boxes[0].pick.detail.find("2 windows"), std::string::npos);
        EXPECT_EQ(out.boxes[1].pick.windowId, 13u);
        EXPECT_NE(out.boxes[1].pick.detail.find("minimized"), std::string::npos);
        // A service has no window: clicking it does nothing.
        EXPECT_EQ(out.boxes[2].pick.windowId, 0u);
        // The pick box reaches above the cap through the app icon.
        EXPECT_GT(out.boxes[0].max.y, apps[0].height + 0.06f + 0.03f);
        EXPECT_GT(out.boxes[1].max.y, apps[1].height + 0.06f + 0.03f);
        // Each window's building carries its app's icon; the service has none.
        ASSERT_EQ(out.icons.size(), 2u);
        EXPECT_EQ(out.icons[0].appId, "org.gnome.Terminal");
        const std::map<std::string, ThumbImage::Tile> tiles{{"org.gnome.Terminal", {0, 0, 0, 0.5f, 0.5f, 1}}};
        EXPECT_EQ(QuadsForIcons(out.icons, tiles).size(), 2u);
        EXPECT_TRUE(QuadsForIcons(out.icons, {}).empty());
        EXPECT_EQ(WindowsOf(windows, "org.gnome.Terminal").size(), 2u);
        EXPECT_TRUE(WindowsOf(windows, "").empty());
    }

    TEST(BuildApps, ATerminalWearsTheCommandItIsRunning)
    {
        std::vector<LandApp> apps(1);
        apps[0] = {"Terminal", 1.0f, 0, {"Terminal", 2e8, 0, 2, "org.gnome.Terminal", "claude", {}}, "", 11};
        const std::vector<OpenWindow> windows{{11, "session", "org.gnome.Terminal", true, false}};
        LandGeometry out;
        BuildApps(Here, apps, windows, true, out);
        ASSERT_EQ(out.icons.size(), 1u);
        EXPECT_EQ(out.icons[0].appId, "claude");
        EXPECT_EQ(out.icons[0].fallback, "org.gnome.Terminal");
        EXPECT_TRUE(out.icons[0].file.empty());
        // Clicking still focuses the terminal, not the command.
        EXPECT_EQ(out.boxes[0].pick.appId, "org.gnome.Terminal");
        EXPECT_NE(out.boxes[0].pick.detail.find("Running claude"), std::string::npos);
    }

    TEST(BuildApps, AWindowRunningClaudeHasALampForWhatItIsUpTo)
    {
        std::vector<LandApp> apps(2);
        apps[0] = {"Terminal", 1.0f, 0, {"Terminal", 2e8, 0, 2, "org.gnome.Terminal", "claude", {}}, "", 11, {ClaudeState::Waiting, "/nowhere/src"}};
        apps[1] = {"Terminal", 1.0f, 0, {"Terminal", 2e8, 0, 2, "org.gnome.Terminal", "claude", {}}, "", 12};
        const std::vector<OpenWindow> windows{{11, "✳ a", "org.gnome.Terminal", true, false}, {12, "~/git", "org.gnome.Terminal", false, false}};
        LandGeometry out;
        BuildApps(Here, apps, windows, true, out);
        // Each a building, its plate and its cap; the first one its lamp too.
        ASSERT_EQ(out.blocks.size(), 7u);
        const BlockInstance& lamp = out.blocks[2];
        EXPECT_GT(lamp.position[2], out.blocks[0].position[2]);
        EXPECT_LT(lamp.position[1], apps[0].height);
        EXPECT_NE(lamp.color[0], SignalsFor(true).ok.x);
        EXPECT_NE(out.boxes[0].pick.detail.find("Claude: waiting for an answer · /nowhere/src"), std::string::npos);
        EXPECT_EQ(out.boxes[1].pick.detail.find("Claude"), std::string::npos);
        // Done is green, at work the trace's cyan.
        for (const auto& [state, color] : {std::pair{ClaudeState::Done, SignalsFor(true).ok}, std::pair{ClaudeState::Working, SignalsFor(true).trace}})
        {
            apps[0].claude.state = state;
            LandGeometry again;
            BuildApps(Here, apps, windows, true, again);
            ASSERT_EQ(again.blocks.size(), 7u);
            EXPECT_NEAR(again.blocks[2].color[1], color.y, 0.2f);
        }
    }

    TEST(WindowsOf, MatchesAUnitsShortNameForTheApp)
    {
        const std::vector<OpenWindow> windows{{1, "web", "org.mozilla.firefox", true, false}, {2, "notes", "org.gnome.TextEditor", false, false}};
        ASSERT_EQ(WindowsOf(windows, "firefox").size(), 1u);
        EXPECT_EQ(WindowsOf(windows, "firefox")[0]->id, 1u);
        EXPECT_EQ(WindowsOf(windows, "org.mozilla.firefox").size(), 1u);
        // Only a whole last part counts.
        EXPECT_TRUE(WindowsOf(windows, "fox").empty());
        EXPECT_TRUE(WindowsOf(windows, "gnome").empty());
    }

    TEST(BuildApps, EachWindowGetsAScreenAboveItsIcon)
    {
        std::vector<LandApp> apps(2);
        apps[0] = {"Terminal", 1.0f, 0, {"Terminal", 2e8, 0, 3, "org.gnome.Terminal"}, "", 11};
        apps[1] = {"pipewire", 0.5f, 0, {"pipewire", 2e7, 0, 3, ""}, "", 0};
        const std::vector<OpenWindow> windows{{12, "Notes", "org.gnome.TextEditor", true, false}, {11, "~/git", "org.gnome.Terminal", false, false}};
        LandGeometry out;
        BuildApps(Here, apps, windows, true, out);
        ASSERT_EQ(out.screens.size(), 1u);
        EXPECT_EQ(out.screens[0].windowId, 11u);
        EXPECT_EQ(out.screens[0].recency, 1u);
        ASSERT_EQ(out.icons.size(), 1u);
        EXPECT_GT(out.screens[0].y, out.icons[0].y + out.icons[0].size / 2);
        // No picture has come yet, so nothing to click above the building.
        EXPECT_EQ(out.boxes.size(), 2u);
        EXPECT_LE(out.boxes[0].max.y, out.screens[0].y);
    }

    TEST(BuildApps, ClickingAPictureFocusesItsWindow)
    {
        std::vector<LandApp> apps(1);
        apps[0] = {"Terminal", 1.0f, 0, {"Terminal", 2e8, 0, 3, "org.gnome.Terminal"}, "", 11};
        const std::vector<OpenWindow> windows{{11, "~/git", "org.gnome.Terminal", true, false}};
        LandGeometry out;
        BuildApps(Here, apps, windows, true, out, {11});
        ASSERT_EQ(out.boxes.size(), 2u);
        EXPECT_EQ(out.boxes[1].pick.windowId, 11u);
        EXPECT_FLOAT_EQ(out.boxes[1].min.y, out.screens[0].y);
        EXPECT_FLOAT_EQ(out.boxes[1].max.y, out.screens[0].y + ScreenSize);
    }

    TEST(WantedPreviews, TakesTheMostRecentlyUsedThatCanBeSeen)
    {
        const std::vector<LandScreen> screens{{1, 0, 0, 0, 3}, {2, 0, 0, 0, 0}, {3, 0, 0, 0, 2}, {4, 0, 0, 0, 1}};
        const auto all = [](const LandScreen&) { return true; };
        EXPECT_EQ(WantedPreviews(screens, 2, all), (std::vector<uint64_t>{2, 4}));
        EXPECT_EQ(WantedPreviews(screens, 9, all), (std::vector<uint64_t>{2, 4, 3, 1}));
        EXPECT_EQ(WantedPreviews(screens, 2, [](const LandScreen& s) { return s.windowId != 2; }), (std::vector<uint64_t>{4, 3}));
        EXPECT_TRUE(WantedPreviews({}, 2, all).empty());
    }

    TEST(QuadForScreen, FitsThePictureAndStandsOnItsBottomEdge)
    {
        const LandScreen screen{7, 1, 2, 3, 0};
        const QuadInstance wide = QuadForScreen(screen, 2.0f);
        EXPECT_FLOAT_EQ(wide.axisU[0], ScreenSize / 2);
        EXPECT_FLOAT_EQ(wide.axisV[1], ScreenSize / 4);
        EXPECT_FLOAT_EQ(wide.center[1], 2 + ScreenSize / 4);
        EXPECT_EQ(wide.billboard, BillboardQuad);
        const QuadInstance tall = QuadForScreen(screen, 0.5f);
        EXPECT_FLOAT_EQ(tall.axisU[0], ScreenSize / 4);
        EXPECT_FLOAT_EQ(tall.axisV[1], ScreenSize / 2);
    }

    TEST(BuildApps, AnAppImageWearsTheIconFoundBesideIt)
    {
        std::vector<LandApp> apps(1);
        apps[0] = {"cursor", 1.0f, 0, {"cursor", 2e8, 0, 4, "cursor", "", "/tmp/cursor.png"}, "", 0};
        LandGeometry out;
        BuildApps(Here, apps, {}, true, out);
        ASSERT_EQ(out.icons.size(), 1u);
        EXPECT_EQ(out.icons[0].appId, "cursor");
        EXPECT_EQ(out.icons[0].file, "/tmp/cursor.png");
        EXPECT_TRUE(out.icons[0].fallback.empty());
    }

    TEST(BuildApps, PaintsTheColumnYellowWhenTheWindowTitleStartsWithAStar)
    {
        std::vector<LandApp> apps(1);
        apps[0] = {"Terminal", 1.0f, 0.2f, {"Terminal", 2e8, 0.2f, 3, "org.gnome.Terminal"}, "", 11};
        const std::vector<OpenWindow> starred{{11, "* build", "org.gnome.Terminal", false, false}};
        LandGeometry starredOut;
        BuildApps(Here, apps, starred, true, starredOut);
        // The color is in the lit plate on top; the column itself is the dark casing.
        ASSERT_GE(starredOut.blocks.size(), 2u);
        EXPECT_FLOAT_EQ(starredOut.blocks[0].color[0], PaletteFor(true).casing.x);
        EXPECT_FLOAT_EQ(starredOut.blocks[1].color[0], SignalsFor(true).warn.x);
        EXPECT_GT(starredOut.blocks[1].emissive, 0);

        const std::vector<OpenWindow> plain{{11, "build", "org.gnome.Terminal", false, false}};
        LandGeometry plainOut;
        BuildApps(Here, apps, plain, true, plainOut);
        ASSERT_GE(plainOut.blocks.size(), 2u);
        EXPECT_FLOAT_EQ(plainOut.blocks[1].color[0], LoadColor(SignalsFor(true), 0.2f).x);
    }

    TEST(AppPlaceKeys, GivesEachWindowItsOwnPlace)
    {
        const std::vector<RunningApp> apps{{"Terminal", 2e8, 0, 3, "org.gnome.Terminal"}, {"pipewire", 2e7, 0, 3, ""}};
        const std::vector<OpenWindow> windows{{11, "a", "org.gnome.Terminal", false, false}, {13, "b", "org.gnome.Terminal", false, false}};
        const auto keys = AppPlaceKeys({"Terminal", "pipewire"}, apps, windows);
        ASSERT_EQ(keys.size(), 3u);
        EXPECT_EQ(AppKeyApp(keys[0]), "Terminal");
        EXPECT_EQ(AppKeyWindow(keys[0]), 11u);
        EXPECT_EQ(AppKeyWindow(keys[1]), 13u);
        EXPECT_EQ(keys[2], "pipewire");
        EXPECT_EQ(AppKeyWindow(keys[2]), 0u);
    }

    TEST(BuildContainers, StandsOnTheOtherSide)
    {
        std::vector<LandContainer> containers(3);
        containers[0] = {"web", 1.0f, 0.3f, {"web", "nginx", "docker", 64e6, 0.3f, 3}};
        containers[2] = {"a-very-long-container-name", 0.5f, 0, {"a-very-long-container-name", "", "podman", 8e6, 0, 1}};
        LandGeometry out;
        BuildContainers(Here, containers, true, out);
        // A dark box, a lid in the engine's color and a lit plate in the load's, each, left of the obelisk.
        ASSERT_EQ(out.blocks.size(), 6u);
        EXPECT_LT(out.blocks[0].position[0], Here.ox - 3);
        EXPECT_FLOAT_EQ(out.blocks[0].color[0], PaletteFor(true).casing.x);
        EXPECT_FLOAT_EQ(out.blocks[1].position[1], 1.0f);
        EXPECT_FLOAT_EQ(out.blocks[1].color[0], SignalsFor(true).down.x);
        EXPECT_FLOAT_EQ(out.blocks[2].color[0], LoadColor(SignalsFor(true), 0.3f).x);
        EXPECT_FLOAT_EQ(out.blocks[4].color[0], SignalsFor(true).up.x);
        EXPECT_EQ(Texts(out), (std::vector<std::string>{"web", "🐳", "a-very-long-…", "🦭"}));
        // The mascot stands on the front face, in the engine's color.
        EXPECT_TRUE(out.labels[1].upright);
        EXPECT_GT(out.labels[1].z, out.blocks[0].position[2] + 0.45f / 2);
        EXPECT_FLOAT_EQ(out.labels[1].y, 0.5f);
        EXPECT_FLOAT_EQ(out.labels[1].color.x, SignalsFor(true).down.x);
        EXPECT_EQ(out.boxes[0].pick.detail, "nginx · docker\n64 MB · 30% CPU · 3 processes");
    }

    TEST(BuildWall, ReddensWithStalls)
    {
        const std::vector<Disk> disks{{"/", 500e9, 400e9, 0}};
        LandGeometry calm, stalled;
        BuildWall(Here, -30, disks, {0.8f}, {0}, 0, 0, true, calm);
        BuildWall(Here, -30, disks, {0.8f}, {0}, StallLevel(30), 30, true, stalled);
        EXPECT_EQ(Texts(calm), (std::vector<std::string>{"/ 80%"}));
        EXPECT_EQ(calm.boxes[0].pick.detail.find("full in"), std::string::npos);
        EXPECT_NE(calm.blocks[0].color[0], stalled.blocks[0].color[0]);
        EXPECT_NE(stalled.boxes[0].pick.detail.find("I/O stalled 30%"), std::string::npos);
    }

    TEST(BuildWall, BuildsASectionPerDisk)
    {
        const std::vector<Disk> disks{{"/", 500e9, 400e9, 0}, {"/home", 1e12, 1e11, 5e6}};
        LandGeometry out;
        BuildWall(Here, -30, disks, {0.8f, 0.1f}, {0, 0.1f}, 0, 0, true, out);
        constexpr size_t TankBlocks = 6;
        EXPECT_EQ(out.blocks.size(), 2 * TankBlocks);
        EXPECT_EQ(Texts(out), (std::vector<std::string>{"/ 80%", "home 10%"}));
        // Fuller sections stand taller.
        EXPECT_GT(out.blocks[1].scale[1], out.blocks[TankBlocks + 1].scale[1]);
        // In front of the river's edge.
        EXPECT_GT(out.blocks[0].position[2], -30);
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

    TEST(QuadsForLabels, FacesTheCamera)
    {
        const std::vector<LandLabel> labels{{"flat", 1, 2, 0.5f, {1, 0, 0}, 1}, {"8080", 3, 4, 0.4f, {0, 1, 0}, 0.5f, true, 0.36f}};
        const std::vector<AtlasRect> rects{{0, 0, 100, 50}, {0, 50, 40, 20}};
        const std::vector<QuadInstance> quads = QuadsForLabels(labels, rects, 200, 100);
        ASSERT_EQ(quads.size(), 2u);
        // Width keeps the text's aspect: 0.5 high, twice as wide. It stands on the floor.
        EXPECT_FLOAT_EQ(quads[0].axisU[0], 0.5f);
        EXPECT_FLOAT_EQ(quads[0].axisV[1], 0.25f);
        EXPECT_FLOAT_EQ(quads[0].center[1], 0.25f + BillboardLift);
        EXPECT_FLOAT_EQ(quads[0].billboard, BillboardQuad);
        EXPECT_FLOAT_EQ(quads[0].uv[2], 0.5f);
        // A plate label keeps its height and still faces the camera.
        EXPECT_FLOAT_EQ(quads[1].axisU[0], 0.4f);
        EXPECT_FLOAT_EQ(quads[1].axisV[1], 0.2f);
        EXPECT_FLOAT_EQ(quads[1].billboard, BillboardQuad);
        EXPECT_FLOAT_EQ(quads[1].center[1], 0.36f);
        EXPECT_FLOAT_EQ(quads[1].uv[1], 0.5f);
        EXPECT_FLOAT_EQ(quads[1].color[3], 0.5f);
    }

    TEST(MarkPart, BoxesTheBlocksAddedSince)
    {
        LandGeometry out;
        out.blocks.push_back(Block(0, 0, 0, 1, 1, 1, {}));
        MarkPart(out, 1);
        EXPECT_TRUE(out.blockRanges.empty());
        out.blocks.push_back(Block(5, 0, 0, 1, 3, 1, {}));
        out.blocks.push_back(Block(8, 0, 2, 1, 1, 1, {}));
        MarkPart(out, 1);
        ASSERT_EQ(out.blockRanges.size(), 1u);
        EXPECT_EQ(out.blockRanges[0].first, 1u);
        EXPECT_EQ(out.blockRanges[0].count, 2u);
        EXPECT_LT(out.blockRanges[0].min.x, 4.5f);
        EXPECT_GT(out.blockRanges[0].max.x, 8.5f);
        EXPECT_GT(out.blockRanges[0].max.y, 3);
    }

    TEST(Landscape, EveryBlockIsInAPart)
    {
        Landscape landscape;
        Layout layout;
        landscape.SetArea(&layout);
        SystemSnapshot snapshot;
        snapshot.cores = {0.5f};
        snapshot.listening = {22};
        snapshot.disks = {{"/", 100e9, 50e9, 0}};
        landscape.SetSnapshot(snapshot, 0);
        uint32_t covered = 0;
        for (const InstanceRange& range : landscape.Geometry().blockRanges)
        {
            EXPECT_EQ(range.first, covered);
            covered += range.count;
        }
        EXPECT_EQ(covered, landscape.Geometry().blocks.size());
    }

    TEST(AssignSlots, KeepsFreesAndFills)
    {
        std::vector<std::string> slots;
        AssignSlots(slots, {"a", "b", "c"}, 3);
        EXPECT_EQ(slots, (std::vector<std::string>{"a", "b", "c"}));
        // b leaves: its place frees, then d takes it; a and c stay.
        AssignSlots(slots, {"c", "a"}, 3);
        EXPECT_EQ(slots, (std::vector<std::string>{"a", "", "c"}));
        AssignSlots(slots, {"d", "e", "a", "c"}, 3);
        EXPECT_EQ(slots, (std::vector<std::string>{"a", "d", "c"}));
    }

    TEST(AppsWorthShowing, KeepsShownAppsThenTheBiggestNewOnes)
    {
        const std::vector<RunningApp> apps{{"tiny", 1e6, 0, 1}, {"busy", 1e6, 0.5f, 1}, {"big", 3e9, 0, 4}, {"mid", 50e6, 0, 2},
            {"shrunk", 1e6, 0, 1}};
        EXPECT_EQ(AppsWorthShowing(apps, {"shrunk", "gone"}), (std::vector<std::string>{"shrunk", "big", "mid", "busy"}));
    }

    TEST(BuildApps, StandsABuildingPerApp)
    {
        std::vector<LandApp> apps(4);
        apps[0] = {"Terminal", 1.5f, 0.2f, {"Terminal", 7e9, 0.2f, 446}, "", 0};
        apps[3] = {"An app with a very long name", 0.6f, 0, {"An app with a very long name", 30e6, 0, 1}, "", 0};
        LandGeometry out;
        BuildApps(Here, apps, {}, true, out);
        // A dark column and the lit plate on top, as tall as the app's memory.
        ASSERT_EQ(out.blocks.size(), 4u);
        EXPECT_FLOAT_EQ(out.blocks[1].position[1] + out.blocks[1].scale[1], 1.5f);
        // Right of the obelisk, the second place behind the first.
        EXPECT_GT(out.blocks[0].position[0], Here.ox + 3);
        EXPECT_EQ(Texts(out), (std::vector<std::string>{"Terminal", "An app with …"}));
        EXPECT_EQ(out.boxes[0].pick.detail, "7.0 GB · 20% CPU · 446 processes");
        EXPECT_EQ(out.boxes[1].pick.title, "An app with a very long name");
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
        snapshot.apps = {{"Terminal", 2e9, 0.3f, 12}, {"tiny", 1e6, 0, 1}};
        snapshot.disks = {{"/", 100e9, 50e9, 0}};
        landscape.SetSnapshot(snapshot, 0);
        const std::vector<std::string> texts = Texts(landscape.Geometry());
        EXPECT_TRUE(Has(texts, "22"));
        EXPECT_TRUE(Has(texts, "8123"));
        EXPECT_TRUE(Has(texts, "a"));
        EXPECT_TRUE(Has(texts, "/ 50%"));
        EXPECT_TRUE(Has(texts, "Terminal"));
        EXPECT_FALSE(Has(texts, "tiny"));
        EXPECT_FALSE(landscape.Geometry().boxes.empty());
    }

    TEST(Landscape, CountsProcessesKilledForMemory)
    {
        Landscape landscape;
        Layout layout;
        landscape.SetArea(&layout);
        SystemSnapshot snapshot;
        snapshot.apps = {{"Terminal", 3e9, 0, 4}};
        landscape.SetSnapshot(snapshot, 0);
        snapshot.apps = {{"Terminal", 1e9, 0, 3}};
        snapshot.oomKills = 1;
        landscape.SetSnapshot(snapshot, 1);
        EXPECT_TRUE(Has(Texts(landscape.Geometry()), "1 process killed for memory"));
        // Sparks fly off the app that lost the memory.
        const Vec3 terminal = AppPlace(DistrictBehind(layout.centerX, layout.centerZ, layout.width, layout.depth), 0);
        const auto& flows = landscape.Geometry().flows;
        EXPECT_TRUE(std::any_of(flows.begin(), flows.end(), [&](const FlowInstance& flow) {
            return flow.params[1] == static_cast<float>(FlowKind::Pulse) && flow.segment[0] == terminal.x && flow.segment[1] == terminal.z;
        }));
        // The count stays up while nothing else is killed.
        snapshot.oomKills = 0;
        landscape.SetSnapshot(snapshot, 2);
        EXPECT_TRUE(Has(Texts(landscape.Geometry()), "1 process killed for memory"));
    }

    TEST(Landscape, ShowsContainersAndLinks)
    {
        Landscape landscape;
        Layout layout;
        landscape.SetArea(&layout);
        SystemSnapshot snapshot;
        snapshot.containers = {{"probe", "alpine", "docker", 1e6, 0, 1}};
        snapshot.links = {{"wlan0", true, false, 0, 0}};
        landscape.SetSnapshot(snapshot, 0);
        EXPECT_TRUE(Has(Texts(landscape.Geometry()), "probe"));
        EXPECT_TRUE(Has(Texts(landscape.Geometry()), "wlan0"));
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

    TEST(Landscape, ASpinnerInAWindowTitleNeedsNoFrames)
    {
        Landscape landscape;
        Layout layout;
        landscape.SetArea(&layout);
        SystemSnapshot snapshot;
        snapshot.apps.push_back({"Terminal", 2e8, 0, 3, "org.gnome.Terminal"});
        landscape.SetWindows({{11, "◐ build", "org.gnome.Terminal", true, false}});
        landscape.SetSnapshot(snapshot, 0);
        GlRenderer sink;
        landscape.Step(0, sink);
        ASSERT_FALSE(landscape.NeedsFrames(0));
        ASSERT_TRUE(Has(Texts(landscape.Geometry()), "build"));

        landscape.SetWindows({{11, "◑ build", "org.gnome.Terminal", true, false}});
        EXPECT_FALSE(landscape.NeedsFrames(0));

        // What can be seen still redraws: other words, and the focus lamp.
        landscape.SetWindows({{11, "◑ test", "org.gnome.Terminal", true, false}});
        EXPECT_TRUE(landscape.NeedsFrames(0));
        EXPECT_TRUE(Has(Texts(landscape.Geometry()), "test"));
        landscape.Step(0, sink);
        landscape.SetWindows({{11, "◑ test", "org.gnome.Terminal", false, false}});
        EXPECT_TRUE(landscape.NeedsFrames(0));
    }

    TEST(WithoutLeadingSymbols, DropsAnimatedSymbolsAndKeepsTheRest)
    {
        EXPECT_EQ(WithoutLeadingSymbols("◐ Reducing usage"), "Reducing usage");
        EXPECT_EQ(WithoutLeadingSymbols("⠋ npm test"), "npm test");
        EXPECT_EQ(WithoutLeadingSymbols("⏱️ timer"), "timer");
        EXPECT_EQ(WithoutLeadingSymbols("◐"), "");
        // ASCII in front means something, and letters of any script are words.
        EXPECT_EQ(WithoutLeadingSymbols("~/git"), "~/git");
        EXPECT_EQ(WithoutLeadingSymbols("* build"), "* build");
        EXPECT_EQ(WithoutLeadingSymbols("日本語"), "日本語");
        EXPECT_EQ(WithoutLeadingSymbols("Éa ◐"), "Éa ◐");
        EXPECT_EQ(WithoutLeadingSymbols(""), "");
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
        EXPECT_EQ(landscape.FrameIntervalMs(0), 50u);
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
