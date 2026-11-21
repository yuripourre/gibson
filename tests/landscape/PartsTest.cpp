#include "Landscape.h"
#include "parts/AppsPart.h"
#include "parts/CircuitsPart.h"
#include "parts/CommandGaugesPart.h"
#include "parts/ContainersPart.h"
#include "parts/CpuPart.h"
#include "parts/LinksPart.h"
#include "parts/MemoryPart.h"
#include "parts/RiverPart.h"
#include "parts/SkyPart.h"
#include "parts/SocketsPart.h"
#include "parts/SymlinksPart.h"
#include "parts/PeerSlots.h"
#include "parts/StocksPart.h"
#include "parts/WallPart.h"
#include "parts/WebPart.h"
#include "Station.h"

#include <gtest/gtest.h>

namespace Gibson
{
    namespace
    {
        // A context with somewhere to stand and its own pulses and commands.
        struct Fixture
        {
            std::vector<Pulse> pulses;
            std::vector<LandCommand> commands;
            Random random = [] { return 0.5; };
            SystemSnapshot snapshot;
            LandContext context;

            Fixture()
            {
                context.district = {0, -10, 20};
                context.hasArea = true;
                context.pulses = &pulses;
                context.commands = &commands;
                context.random = &random;
                context.snapshot = &snapshot;
            }

            void Update(LandPart& part, const SystemSnapshot& next)
            {
                snapshot = next;
                part.Update(snapshot, context);
                context.firstSample = false;
            }

            LandGeometry Build(const LandPart& part)
            {
                LandGeometry out;
                part.Build(context, out);
                return out;
            }
        };

        // Counts what the landscape asks of it.
        class CountingPart : public LandPart
        {
        public:
            int updates{}, builds{};
            Motion motion{Motion::None};
            bool changing{};
            void Update(const SystemSnapshot&, LandContext&) override { ++updates; }
            void Build(LandContext&, LandGeometry& out) const override
            {
                ++const_cast<CountingPart*>(this)->builds;
                out.blocks.push_back(Block(0, 0, 0, 1, 1, 1, {}));
            }
            Motion MotionAt(const LandContext&, float) const override { return motion; }
            bool ChangesOverTime(const LandContext&, float) const override { return changing; }
        };
    }

    TEST(SkyPart, WarmsWithMemoryInUse)
    {
        Fixture f;
        SkyPart sky;
        const SkyColors calm = sky.Colors(true);
        SystemSnapshot s;
        s.memTotal = 100;
        s.memUsed = 95;
        f.Update(sky, s);
        EXPECT_NE(sky.Colors(true).horizon.x, calm.horizon.x);
        EXPECT_TRUE(f.Build(sky).blocks.empty());
    }

    TEST(SymlinksPart, DrawsADashedLinePerLinkWithoutASnapshot)
    {
        Fixture f;
        SymlinksPart part;
        part.Set({{0, 0, 3, 4}, {1, 1, 2, 2}});
        EXPECT_FALSE(part.NeedsSnapshot());
        const LandGeometry out = f.Build(part);
        ASSERT_EQ(out.flows.size(), 2u);
        EXPECT_EQ(out.flows[0].params[1], static_cast<float>(FlowKind::Dashes));
    }

    TEST(WebPart, StandsOnThePadOnlyWhileBrowserTerminalsAreOn)
    {
        Fixture f;
        WebPart part;
        EXPECT_FALSE(part.NeedsSnapshot());
        const LandGeometry off = f.Build(part);
        EXPECT_TRUE(off.blocks.empty());
        EXPECT_TRUE(off.boxes.empty());

        part.Set(true, "http://pc:47616");
        const LandGeometry on = f.Build(part);
        // One mesh, a tube, and nothing made of blocks.
        EXPECT_TRUE(on.blocks.empty());
        ASSERT_EQ(on.models.size(), 1u);
        EXPECT_EQ(on.models[0].instances.size(), 1u);
        EXPECT_TRUE(on.models[0].mesh->colored);
        ASSERT_EQ(on.boxes.size(), 1u);
        EXPECT_EQ(on.boxes[0].pick.uri, WebBeaconUri);
        EXPECT_EQ(on.boxes[0].pick.detail, "http://pc:47616");
        // On this computer's pad, in front of the tanks and inside its edge.
        const Vec3 center = LocalStationCenter(f.context.district);
        EXPECT_GT(on.boxes[0].min.z, center.z);
        EXPECT_LE(on.boxes[0].max.z, center.z + LocalScale().padDepth / 2 + 0.05f);
    }

    TEST(CircuitsPart, HandsTheRemotesOnAndPulsesForNewOnes)
    {
        Fixture f;
        CircuitsPart part;
        SystemSnapshot s;
        Socket socket;
        socket.remote = "1.2.3.4";
        socket.remotePort = 443;
        socket.established = true;
        socket.outgoing = true;
        s.sockets = {socket};
        f.Update(part, s);
        ASSERT_EQ(f.context.remotes.size(), 1u);
        // The first sample has nothing to compare with.
        EXPECT_TRUE(f.pulses.empty());
        socket.remote = "5.6.7.8";
        s.sockets.push_back(socket);
        f.Update(part, s);
        EXPECT_EQ(f.context.remotes.size(), 2u);
        EXPECT_FALSE(f.pulses.empty());
        EXPECT_FALSE(f.Build(part).blocks.empty());
    }

    TEST(CommandGaugesPart, MovesWhileACommandRunsAndFlashesWhenItStops)
    {
        Fixture f;
        CommandGaugesPart part;
        EXPECT_EQ(part.MotionAt(f.context, 0), Motion::None);
        LandCommand command;
        command.mark = {"1", 0, 0};
        command.state.unit = "gibson-cmd-1";
        command.state.status = CommandState::Status::Running;
        f.commands.push_back(command);
        EXPECT_EQ(part.MotionAt(f.context, 0), Motion::Slow);
        EXPECT_TRUE(part.ChangesOverTime(f.context, 0));
        f.commands[0].state.status = CommandState::Status::Exited;
        f.commands[0].stoppedAt = 10;
        EXPECT_EQ(part.MotionAt(f.context, 11), Motion::Smooth);
        EXPECT_EQ(part.MotionAt(f.context, 10 + FlashSeconds + 1), Motion::None);
    }

    TEST(CpuPart, QuantizesPackageTemperatureOnTheLabel)
    {
        Fixture f;
        CpuPart part;
        SystemSnapshot s;
        s.cores = {0.5f};
        s.cpu = 0.5f;
        s.packageTemp = 81;
        f.Update(part, s);
        EXPECT_EQ(f.Build(part).labels[0].text, "CPU 50%  ·  80 °C");
    }

    TEST(AppsAndMemoryParts, AKillSparksOffTheAppThatLostTheMemory)
    {
        Fixture f;
        AppsPart apps;
        MemoryPart memory;
        SystemSnapshot s;
        s.memTotal = 16e9;
        s.memUsed = 8e9;
        s.apps = {{"Browser", 4e9, 0, 10}, {"Editor", 1e9, 0, 3}};
        f.Update(apps, s);
        f.Update(memory, s);
        EXPECT_FALSE(f.context.memoryLoss);
        s.apps[0].memory = 0.5e9;
        s.oomKills = 1;
        f.Update(apps, s);
        ASSERT_TRUE(f.context.memoryLoss);
        EXPECT_FLOAT_EQ(f.context.memoryLoss->x, AppPlace(f.context.district, 0).x);
        f.Update(memory, s);
        EXPECT_EQ(f.pulses.size(), 8u);
        EXPECT_EQ(f.pulses[0].x0, f.context.memoryLoss->x);
        const LandGeometry tank = f.Build(memory);
        EXPECT_EQ(tank.labels.back().text, "1 process killed for memory");
    }

    TEST(AppsPart, LightsTheLampOfAWindowRunningClaude)
    {
        Fixture f;
        AppsPart apps;
        SystemSnapshot s;
        RunningApp terminal{"Terminal", 2e8, 0, 3, "org.gnome.Terminal", "claude"};
        terminal.claude = {{"10", "waiting", 1, "/x", "x-1"}};
        s.apps = {terminal, {"Browser", 4e8, 0, 10, "org.mozilla.firefox"}};
        apps.SetWindows({{11, "✳ Fix it", "org.gnome.Terminal", true, false}, {12, "◐ Loading", "org.mozilla.firefox", false, false}}, 1000);
        f.context.wallUs = 1'000'000;
        f.Update(apps, s);
        bool waiting = false;
        for (const LandBox& box : f.Build(apps).boxes)
        {
            waiting = waiting || box.pick.detail.find("Claude: waiting for an answer · /x") != std::string::npos;
            // A browser's spinner is not Claude.
            EXPECT_TRUE(box.pick.windowId != 12 || box.pick.detail.find("Claude") == std::string::npos);
        }
        EXPECT_TRUE(waiting);
        // Back at work: the title says so at once.
        apps.SetWindows({{11, "◐ Fix it", "org.gnome.Terminal", true, false}, {12, "◐ Loading", "org.mozilla.firefox", false, false}}, 2000);
        bool working = false;
        for (const LandBox& box : f.Build(apps).boxes)
        {
            working = working || box.pick.detail.find("Claude: working") != std::string::npos;
        }
        EXPECT_TRUE(working);
    }

    TEST(MemoryPart, ForgetsKillsAfterAnHour)
    {
        Fixture f;
        MemoryPart memory;
        SystemSnapshot s;
        s.oomKills = 2;
        f.context.wallUs = 0;
        f.Update(memory, s);
        s.oomKills = 0;
        f.context.wallUs = MemoryPart::KillMemory / 2;
        f.Update(memory, s);
        EXPECT_EQ(f.Build(memory).labels.size(), 2u);
        f.context.wallUs = MemoryPart::KillMemory + 1;
        f.Update(memory, s);
        EXPECT_EQ(f.Build(memory).labels.size(), 1u);
    }

    TEST(SocketsPart, KeepsPortsInPlaceAndMarksExposedOnes)
    {
        Fixture f;
        SocketsPart part;
        SystemSnapshot s;
        s.listening = {22, 8080};
        s.exposed = {8080};
        f.Update(part, s);
        const LandGeometry out = f.Build(part);
        ASSERT_EQ(out.labels.size(), 2u);
        EXPECT_NE(out.labels[0].color.x, out.labels[1].color.x);
    }

    TEST(SocketsPart, SaysWhoListensOnEachPort)
    {
        Fixture f;
        SocketsPart part;
        SystemSnapshot s;
        s.listening = {22, 8080};
        s.listenerOwners[8080] = {"node", {}};
        f.Update(part, s);
        const LandGeometry out = f.Build(part);
        ASSERT_EQ(out.boxes.size(), 2u);
        EXPECT_EQ(out.boxes[0].pick.detail.find("Opened by"), std::string::npos);
        EXPECT_NE(out.boxes[1].pick.detail.find("Opened by node"), std::string::npos);
    }

    TEST(ContainersPart, ShowsEveryContainer)
    {
        Fixture f;
        ContainersPart part;
        SystemSnapshot s;
        s.containers = {{"web", "nginx", "docker", 64e6, 0.2f, 3}, {"db", "", "podman", 1e6, 0, 1}};
        f.Update(part, s);
        EXPECT_EQ(f.Build(part).blocks.size(), 6u);
    }

    TEST(RiverPart, FlowsWithTrafficAndHandsOnItsEdge)
    {
        Fixture f;
        RiverPart part;
        SystemSnapshot s;
        f.Update(part, s);
        EXPECT_EQ(part.MotionAt(f.context, 0), Motion::None);
        s.rxRate = 5e6;
        f.Update(part, s);
        EXPECT_EQ(part.MotionAt(f.context, 0), Motion::Smooth);
        f.Build(part);
        EXPECT_LT(f.context.riverBack, f.context.district.oz);
        f.context.hasArea = false;
        EXPECT_EQ(part.MotionAt(f.context, 0), Motion::None);
    }

    TEST(LinksAndWallParts, StandWhereTheirSamplesSay)
    {
        Fixture f;
        LinksPart links;
        WallPart wall;
        SystemSnapshot s;
        s.links = {{"wlan0", true, false, 0, 0}};
        s.disks = {{"/", 100e9, 50e9, 0}};
        f.Update(links, s);
        f.Update(wall, s);
        EXPECT_EQ(f.Build(links).labels[0].text, "wlan0");
        const LandGeometry out = f.Build(wall);
        ASSERT_FALSE(out.blocks.empty());
        const Vec3 station = LocalStationCenter(f.context.district);
        EXPECT_NEAR(out.blocks[0].position[0], station.x + LocalScale().diskX, 0.01f);
        // The tank's foot, centered on its place.
        EXPECT_NEAR(out.blocks[2].position[2], station.z + LocalScale().tankZ, 0.01f);
        // The links stand between the station and the water.
        EXPECT_LT(f.Build(links).labels[0].z, out.blocks[0].position[2]);
    }

    TEST(Landscape, RunsAddedPartsAndPacesFramesByTheirMotion)
    {
        Landscape landscape;
        auto owned = std::make_unique<CountingPart>();
        CountingPart* part = owned.get();
        landscape.AddPart(std::move(owned));
        Layout layout;
        landscape.SetArea(&layout);
        landscape.SetSnapshot({}, 0);
        EXPECT_EQ(part->updates, 1);
        EXPECT_GE(part->builds, 1);
        GlRenderer sink;
        landscape.Step(0, sink);
        EXPECT_FALSE(landscape.NeedsFrames(0));
        part->motion = Motion::Slow;
        EXPECT_TRUE(landscape.NeedsFrames(0));
        EXPECT_EQ(landscape.FrameIntervalMs(0), 250u);
        part->motion = Motion::Heartbeat;
        EXPECT_EQ(landscape.FrameIntervalMs(0), 83u);
        part->motion = Motion::Smooth;
        EXPECT_EQ(landscape.FrameIntervalMs(0), 50u);
        // On a weak computer every beat is slower.
        landscape.SetLowPower(true);
        EXPECT_EQ(landscape.FrameIntervalMs(0), 100u);
        part->motion = Motion::Heartbeat;
        EXPECT_EQ(landscape.FrameIntervalMs(0), 249u);
        part->motion = Motion::Slow;
        EXPECT_EQ(landscape.FrameIntervalMs(0), 1000u);
        landscape.SetLowPower(false);
        // A part that changes with time is rebuilt every step.
        part->changing = true;
        const int before = part->builds;
        landscape.Step(1, sink);
        landscape.Step(2, sink);
        EXPECT_EQ(part->builds, before + 2);
        // Its blocks are a culling range of their own.
        EXPECT_EQ(landscape.Geometry().blockRanges.back().count, 1u);
    }

    TEST(StocksPart, DrawsNothingUntilItHasBars)
    {
        Fixture f;
        StocksPart part;
        const LandGeometry empty = f.Build(part);
        EXPECT_TRUE(empty.blocks.empty());
        EXPECT_TRUE(empty.pads.empty());
        EXPECT_TRUE(empty.boxes.empty());
        EXPECT_FALSE(part.Set({}));
    }

    TEST(StocksPart, BuildsBothPanelsPastTheRiver)
    {
        Fixture f;
        f.context.dark = true;
        StockCharts charts;
        charts.index = {{"2024-11-20 10:00", 1, 100, 110, 90, 108}, {"2024-11-20 10:05", 2, 104, 112, 100, 110}};
        charts.msft = {{"2024-11-20 10:00", 1, 400, 410, 390, 395}};
        StocksPart part;
        EXPECT_TRUE(part.Set(charts));
        EXPECT_FALSE(part.Set(charts));
        const LandGeometry out = f.Build(part);

        ASSERT_EQ(out.pads.size(), 1u);
        EXPECT_LT(out.pads[0].maxZ, RiverFarEdge(f.context.district));
        const float centerZ = (out.pads[0].minZ + out.pads[0].maxZ) / 2;
        const float centerX = (out.pads[0].minX + out.pads[0].maxX) / 2;
        const Vec3 island = StockIslandCenter(f.context.district);
        EXPECT_FLOAT_EQ(centerX, island.x);
        EXPECT_FLOAT_EQ(centerZ, island.z);
        const float stockHalf = (out.pads[0].maxZ - out.pads[0].minZ) / 2;
        const float peerHalf = IslandScale().padDepth / 2;
        for (size_t slot = 0; slot < PeerSlots::MaxDoors; ++slot)
        {
            const Vec3 peer = IslandCenter(f.context.district, slot, PeerSlots::MaxDoors);
            EXPECT_GT(std::abs(centerZ - peer.z), stockHalf + peerHalf);
        }

        const Signals& signals = SignalsFor(true);
        int ups = 0;
        int downs = 0;
        for (const BlockInstance& block : out.blocks)
        {
            const bool up = block.color[0] == signals.ok.x && block.color[1] == signals.ok.y && block.color[2] == signals.ok.z;
            const bool down = block.color[0] == signals.hot.x && block.color[1] == signals.hot.y && block.color[2] == signals.hot.z;
            ups += up ? 1 : 0;
            downs += down ? 1 : 0;
        }
        // A wick and a body: two up candles on the index, one down candle for MSFT.
        EXPECT_EQ(ups, 4);
        EXPECT_EQ(downs, 2);

        int candles = 0;
        bool deck = false;
        for (const LandBox& box : out.boxes)
        {
            EXPECT_EQ(box.pick.uri, StockIslandUri);
            if (box.pick.detail.find("Open") != std::string::npos)
            {
                ++candles;
            }
            deck = deck || box.pick.title == "Stocks";
        }
        EXPECT_EQ(candles, 3);
        EXPECT_TRUE(deck);
        ASSERT_EQ(out.labels.size(), 2u);
        EXPECT_NE(out.labels[0].text.find("S&P 500"), std::string::npos);
        EXPECT_NE(out.labels[0].text.find(FormatQuote(charts.index.back().close)), std::string::npos);
        EXPECT_NE(out.labels[0].text.find(FormatRangeChange(charts.index.front().open, charts.index.back().close)), std::string::npos);
        EXPECT_NE(out.labels[1].text.find("MSFT"), std::string::npos);
        EXPECT_NE(out.labels[1].text.find(FormatQuote(charts.msft.back().close)), std::string::npos);
        EXPECT_NE(out.labels[1].text.find(FormatRangeChange(charts.msft.front().open, charts.msft.back().close)), std::string::npos);
        const TextColors& labelColors = TextColorsFor(true);
        EXPECT_FLOAT_EQ(out.labels[0].color.x, labelColors.ok.x);
        EXPECT_FLOAT_EQ(out.labels[0].color.y, labelColors.ok.y);
        EXPECT_FLOAT_EQ(out.labels[0].color.z, labelColors.ok.z);
        EXPECT_FLOAT_EQ(out.labels[1].color.x, labelColors.alert.x);
        EXPECT_FLOAT_EQ(out.labels[1].color.y, labelColors.alert.y);
        EXPECT_FLOAT_EQ(out.labels[1].color.z, labelColors.alert.z);
        EXPECT_LT(out.labels[0].x, centerX);
        EXPECT_GT(out.labels[1].x, centerX);
        EXPECT_GT(out.labels[0].z, out.pads[0].maxZ + TankLabelGap);
        EXPECT_GT(out.labels[1].z, out.pads[0].maxZ + TankLabelGap);
        EXPECT_LT(out.labels[0].z, RiverFarEdge(f.context.district));
    }
}
