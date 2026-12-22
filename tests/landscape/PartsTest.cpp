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
#include "parts/NeighbourParts.h"
#include "DeviceIcons.h"
#include "DeviceInventory.h"
#include "parts/StocksPart.h"
#include "parts/WallPart.h"
#include "parts/WebPart.h"
#include "Station.h"
#include "VecMath.h"

#include <gtest/gtest.h>

#include <algorithm>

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

    TEST(CpuPart, QuantizesPackageTemperatureOnTheTank)
    {
        Fixture f;
        CpuPart part, exact;
        SystemSnapshot s;
        s.cores = {0.5f};
        s.cpu = 0.5f;
        s.packageTemp = 81;
        f.Update(part, s);
        const LandGeometry near = f.Build(part);
        s.packageTemp = 80;
        f.Update(exact, s);
        const LandGeometry round = f.Build(exact);
        // 81 °C is drawn as 80 °C: the same pyramid and tank.
        ASSERT_EQ(near.blocks.size(), round.blocks.size());
        for (size_t i = 0; i < near.blocks.size(); ++i)
        {
            EXPECT_FLOAT_EQ(near.blocks[i].scale[1], round.blocks[i].scale[1]) << i;
            EXPECT_FLOAT_EQ(near.blocks[i].color[0], round.blocks[i].color[0]) << i;
        }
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

    TEST(NeighbourParts, DrawNothingUntilAskedAndSaySoWhenTheyCannot)
    {
        Fixture f;
        NeighboursPart part;
        EXPECT_FALSE(part.SetDevices({}));
        EXPECT_FALSE(part.SetWifi({}));
        EXPECT_TRUE(f.Build(part).blocks.empty());
        // Asked for, with no Wi-Fi to read: one dark mast that says why.
        EXPECT_TRUE(part.SetWifi({{}, "NetworkManager is not running."}));
        const LandGeometry out = f.Build(part);
        ASSERT_EQ(out.boxes.size(), 1u);
        EXPECT_EQ(out.boxes[0].pick.detail, "NetworkManager is not running.");
        EXPECT_TRUE(out.flows.empty());
    }

    namespace
    {
        std::vector<NetworkDevice> SomeDevices()
        {
            return {
                {"192.168.50.1", "10:7c:61:7a:cc:b0", "", "ASUSTek COMPUTER INC.", "wlan0", true, 1000},
                {"192.168.50.94", "8a:55:dc:fd:10:90", "Pixel-7-Pro", "private address", "wlan0", false, 1000},
                {"192.168.50.120", "b8:27:eb:12:34:56", "", "Raspberry Pi Foundation", "eth0", false, 200},
            };
        }
    }

    TEST(NeighbourParts, DevicesStandOnTheNearBankLeftOfTheLampPostsTheRouterFirst)
    {
        Fixture f;
        f.context.wallUs = 1000LL * 1000000;
        NeighboursPart part;
        std::vector<NetworkDevice> devices = SomeDevices();
        // What a TV says it is shows in its card.
        std::vector<NetworkDevice> told = devices;
        told[1].model = "Sony BRAVIA KD-50X85J";
        told[1].software = "Cast 3.72.446070, no update waiting · Sony API 5.7.0";
        told[1].label = "Family Room Sala";
        EXPECT_TRUE(part.SetDevices(told));
        const std::string card = f.Build(part).boxes[1].pick.detail;
        EXPECT_NE(card.find("\nSony BRAVIA KD-50X85J"), std::string::npos) << card;
        EXPECT_NE(card.find("Software: Cast 3.72.446070, no update waiting · Sony API 5.7.0"), std::string::npos) << card;
        EXPECT_NE(card.find("Called “Family Room Sala” in Google Home"), std::string::npos) << card;
        EXPECT_TRUE(part.SetDevices(devices));
        EXPECT_FALSE(part.SetDevices(devices));
        const LandGeometry out = f.Build(part);
        ASSERT_EQ(out.boxes.size(), 3u);
        EXPECT_EQ(out.boxes[0].pick.title, "ASUSTek COMPUTER INC.");
        EXPECT_NE(out.boxes[0].pick.detail.find("The router"), std::string::npos);
        EXPECT_EQ(out.boxes[1].pick.title, "Pixel-7-Pro");
        EXPECT_NE(out.boxes[2].pick.detail.find("seen 13m ago"), std::string::npos) << out.boxes[2].pick.detail;
        // On the lamp posts' row, left of the first one and of each other, clear of it.
        float previous = LinkPostX(f.context.district, 0);
        for (const LandBox& box : out.boxes)
        {
            EXPECT_FLOAT_EQ((box.min.z + box.max.z) / 2, LinkPostZ(f.context.district));
            EXPECT_LT(box.max.x, previous - 0.3f);
            previous = box.min.x;
        }
        // In front of the river, behind the other computers' islands.
        EXPECT_GT(LinkPostZ(f.context.district), RiverNearEdge(f.context.district));
        const Vec3 island = IslandCenter(f.context.district, 0, PeerSlots::MaxDoors);
        EXPECT_LT(LinkPostZ(f.context.district) + 0.5f, island.z - IslandScale().padDepth / 2);
        // Without Wi-Fi to join, no bus.
        EXPECT_TRUE(out.flows.empty());
        // Each answers to its own right-click menu.
        EXPECT_EQ(out.boxes[1].pick.uri, std::string(DeviceUriScheme) + "192.168.50.94");
        EXPECT_NE(out.boxes[1].pick.detail.find("Right-click to check it"), std::string::npos);
        // A red flag from Check This Device paints a plain device the alarm's color and says why.
        // The phone wears a model, so the flag is checked on the Pi, which stays a block.
        std::vector<NetworkDevice> flagged = devices;
        flagged[2].warning = "Open: ADB (Android debugging) (5555)";
        EXPECT_TRUE(part.SetDevices(flagged));
        const LandGeometry red = f.Build(part);
        EXPECT_NE(red.boxes[2].pick.detail.find("Red flag: Open: ADB"), std::string::npos);
        const Vec3 alert = SignalsFor(f.context.dark).alert;
        EXPECT_TRUE(std::any_of(red.blocks.begin(), red.blocks.end(), [&](const BlockInstance& b) {
            return std::fabs(b.color[0] - alert.x) < 1e-4f && std::fabs(b.color[1] - alert.y) < 1e-4f;
        }));
        EXPECT_TRUE(part.SetDevices(devices));
        // A device keeps its place when another goes.
        const Vec3 pixel = NetworkDevicePlace(f.context.district, 1);
        devices.erase(devices.begin());
        EXPECT_TRUE(part.SetDevices(devices));
        const LandGeometry fewer = f.Build(part);
        ASSERT_EQ(fewer.boxes.size(), 2u);
        EXPECT_FLOAT_EQ((fewer.boxes[0].min.x + fewer.boxes[0].max.x) / 2, pixel.x);
    }

    TEST(NeighbourParts, AGoogleNestStandsAsTheNestMini)
    {
        Fixture f;
        f.context.wallUs = 1000LL * 1000000;
        NeighboursPart part;
        // The model it announces, not its hostname: "Kitchen" says nothing by itself.
        NetworkDevice nest{"192.168.50.9", "cc:f4:11:9a:09:a1", "Kitchen", "Google, Inc.", "wlan0", false, 1000};
        nest.model = "Google Nest Mini";
        NetworkDevice cast{"192.168.50.10", "54:60:09:aa:bb:cc", "Chromecast", "Google, Inc.", "wlan0", false, 1000};
        cast.model = "Chromecast";
        EXPECT_TRUE(part.SetDevices({nest, cast}));
        const LandGeometry out = f.Build(part);
        ASSERT_EQ(out.models.size(), 1u);
        ASSERT_EQ(out.models[0].instances.size(), 1u);
        const Vec3 at = NetworkDevicePlace(f.context.district, 0);
        EXPECT_FLOAT_EQ(out.models[0].instances[0].position[0], at.x);
        EXPECT_FLOAT_EQ(out.models[0].instances[0].position[2], at.z);
        EXPECT_FLOAT_EQ(out.models[0].instances[0].tint[0], 1.0f);
        EXPECT_EQ(out.boxes[0].pick.title, "Kitchen");
        EXPECT_NE(out.boxes[0].pick.detail.find("Google Nest Mini"), std::string::npos);
        // The Nest is the model; the Chromecast stays a block.
        EXPECT_TRUE(std::none_of(out.blocks.begin(), out.blocks.end(), [&](const BlockInstance& block) { return std::fabs(block.position[0] - at.x) < 0.01f; }));
        const Vec3 other = NetworkDevicePlace(f.context.district, 1);
        EXPECT_TRUE(std::any_of(out.blocks.begin(), out.blocks.end(), [&](const BlockInstance& block) { return std::fabs(block.position[0] - other.x) < 0.01f; }));
        // The name in Google Home counts too, and a red flag tints the model.
        nest.model.clear();
        nest.label = "Nest";
        nest.warning = "Open: ADB (Android debugging) (5555)";
        EXPECT_TRUE(part.SetDevices({nest}));
        const LandGeometry red = f.Build(part);
        ASSERT_EQ(red.models.size(), 1u);
        const Vec3 alert = SignalsFor(f.context.dark).alert;
        EXPECT_NEAR(red.models[0].instances[0].tint[0], alert.x, 1e-4f);
        EXPECT_NEAR(red.models[0].instances[0].tint[1], alert.y, 1e-4f);
        EXPECT_NEAR(red.models[0].instances[0].tint[2], alert.z, 1e-4f);
        EXPECT_TRUE(red.blocks.empty());
    }

    TEST(NeighbourParts, AnIphoneStandsAsItselfAndAnotherPhoneAsTheNokia)
    {
        Fixture f;
        f.context.wallUs = 1000LL * 1000000;
        const std::vector<DeviceIconRule> rules = LoadDeviceIcons(InventoryFolders());
        NetworkDevice iphone{"192.168.50.20", "aa:bb:cc:dd:ee:01", "Yuris-iPhone", "Apple, Inc.", "wlan0", false, 1000};
        NetworkDevice pixel{"192.168.50.21", "aa:bb:cc:dd:ee:02", "Pixel-7-Pro", "private address", "wlan0", false, 1000};
        const DeviceIconRule* iphoneRule = IconForDevice(rules, iphone);
        const DeviceIconRule* pixelRule = IconForDevice(rules, pixel);
        ASSERT_NE(iphoneRule, nullptr);
        ASSERT_NE(pixelRule, nullptr);
        EXPECT_NE(iphoneRule->model.find("iphone.glb"), std::string::npos);
        EXPECT_NE(pixelRule->model.find("nokia.glb"), std::string::npos);
        NeighboursPart part;
        EXPECT_TRUE(part.SetDevices({iphone, pixel}));
        const LandGeometry out = f.Build(part);
        ASSERT_EQ(out.models.size(), 2u);
        EXPECT_NE(out.models[0].mesh, out.models[1].mesh);
        // The iPhone's screen faces its own -Z; the rule turns it toward the viewer.
        ASSERT_FALSE(out.models[0].instances.empty());
        ASSERT_FALSE(out.models[1].instances.empty());
        EXPECT_NEAR(out.models[0].instances[0].yaw, Pi, 1e-4f);
        EXPECT_FLOAT_EQ(out.models[1].instances[0].yaw, 0);
        EXPECT_TRUE(out.blocks.empty());
        EXPECT_EQ(out.boxes[0].pick.title, "Yuris-iPhone");
        EXPECT_EQ(out.boxes[1].pick.title, "Pixel-7-Pro");
    }

    TEST(NeighbourParts, WifiMastsStandAtTheWatersEdgeInOrderOfTheirNames)
    {
        Fixture f;
        NeighboursPart part;
        WifiScan scan;
        // As the scan has them: the one we are on first, then by strength.
        scan.networks = {{"Home", 97, 2457, "WPA2", true, "wlan0", 2}, {"cafe", 40, 2412, "Open", false, "", 1},
            {"(hidden)", 20, 5180, "WPA3", false, "", 1}, {"Attic", 30, 2412, "WPA2", false, "", 1}};
        EXPECT_TRUE(part.SetWifi(scan));
        const LandGeometry out = f.Build(part);
        // Four masts, then this computer's card behind its pad.
        ASSERT_EQ(out.boxes.size(), 5u);
        EXPECT_EQ(out.boxes[4].pick.title, "wlan0");
        // By name, ignoring case, the hidden last; left to right, centred on the district.
        std::vector<std::string> names;
        for (size_t i = 0; i < 4; ++i)
        {
            names.push_back(out.boxes[i].pick.title);
            if (i > 0)
            {
                EXPECT_GT(out.boxes[i].min.x, out.boxes[i - 1].max.x);
            }
        }
        EXPECT_EQ(names, (std::vector<std::string>{"Attic", "cafe", "Home", "(hidden)"}));
        const float middle = (out.boxes[0].min.x + out.boxes[3].max.x) / 2;
        EXPECT_NEAR(middle, f.context.district.ox, 0.01f);
        // Right at the water's edge, in front of the bus and the devices' row.
        for (size_t i = 0; i < 4; ++i)
        {
            const float z = (out.boxes[i].min.z + out.boxes[i].max.z) / 2;
            EXPECT_GT(z, RiverNearEdge(f.context.district));
            EXPECT_LT(z, RiverNearEdge(f.context.district) + 0.15f);
        }
        EXPECT_LT(NeighbourBusZ(f.context.district), LinkPostZ(f.context.district) - 0.3f);
        // Height is still the signal on the pole, not the pick box: Home (97%) the tallest,
        // the hidden (20%) the shortest, even though its 5 GHz antenna is shorter than 2.4.
        auto poleAt = [&](float x) {
            return std::find_if(out.blocks.begin(), out.blocks.end(), [&](const BlockInstance& b) {
                return std::fabs(b.position[0] - x) < 0.01f && std::fabs(b.position[1]) < 0.01f && std::fabs(b.scale[0] - 0.06f) < 0.01f;
            });
        };
        const float atticPole = poleAt(WifiMastPlace(f.context.district, 0, 4).x)->scale[1];
        const float homePole = poleAt(WifiMastPlace(f.context.district, 2, 4).x)->scale[1];
        const float hiddenPole = poleAt(WifiMastPlace(f.context.district, 3, 4).x)->scale[1];
        EXPECT_GT(homePole, atticPole);
        EXPECT_GT(atticPole, hiddenPole);
        EXPECT_NE(out.boxes[2].pick.detail.find("This computer is on it (wlan0)"), std::string::npos);
        EXPECT_NE(out.boxes[1].pick.detail.find("Not protected"), std::string::npos);
        EXPECT_EQ(out.boxes[3].pick.detail.rfind("Signal 20% · 5 GHz, channel 36 · WPA3", 0), 0u) << out.boxes[3].pick.detail;
        // Names stand above the lamps, not on the bank.
        for (const LandLabel& label : out.labels)
        {
            EXPECT_TRUE(label.upright);
        }
        // The bus goes up the mast we are on, wherever its name puts it.
        const Vec3 home = WifiMastPlace(f.context.district, 2, 4);
        EXPECT_TRUE(std::any_of(out.flows.begin(), out.flows.end(), [&](const FlowInstance& flow) {
            return std::fabs(flow.segment[0] - home.x) < 0.01f && std::fabs(flow.segment[2] - home.x) < 0.01f &&
                   std::fabs(std::min(flow.segment[1], flow.segment[3]) - home.z) < 0.05f;
        }));
    }

    TEST(NeighbourParts, WifiMastsShowTheBandAsAnAntennaAndTheChannelAsABead)
    {
        Fixture f;
        NeighboursPart part;
        // Same signal so only frequency and channel change the shape; weak24 shares a24low's channel.
        WifiScan scan;
        scan.networks = {{"a24low", 50, 2412, "WPA2", false, "", 1}, {"a24high", 50, 2462, "WPA2", false, "", 1},
            {"a5low", 50, 5180, "WPA2", false, "", 1}, {"a5high", 50, 5825, "WPA2", false, "", 1},
            {"a6low", 50, 5955, "WPA2", false, "", 1}, {"a6high", 50, 7115, "WPA2", false, "", 1},
            {"unknown", 50, 0, "WPA2", true, "wlan0", 1}, {"open24", 50, 2412, "Open", false, "", 1},
            {"weak24", 10, 2412, "WPA2", false, "", 1}};
        EXPECT_TRUE(part.SetWifi(scan));
        const LandGeometry out = f.Build(part);
        const Vec3 gold = MarkerColor(f.context.dark);
        const Vec3 blue = Hex(f.context.dark ? 0x4aa8ff : 0x2a6fd4);
        const Vec3 stone = SignalsFor(f.context.dark).stone;
        const Vec3 ok = SignalsFor(f.context.dark).ok;
        const Vec3 hot = SignalsFor(f.context.dark).hot;
        constexpr float AntennaWidth = 0.03f;
        constexpr float Bead = 0.08f;
        constexpr float BeadFloor = 0.04f;
        constexpr float ChannelSpan = 1.0f;
        constexpr float ChannelPoleMin = BeadFloor + ChannelSpan + Bead;
        constexpr float Lamp = 0.16f;
        constexpr float Pole = 0.06f;
        constexpr float Step24 = ChannelSpan / 13.0f;
        constexpr float Step5 = ChannelSpan / 154.0f;
        constexpr float Step6 = ChannelSpan / 232.0f;
        auto atName = [&](const std::string& name) {
            const auto box = std::find_if(out.boxes.begin(), out.boxes.end(), [&](const LandBox& b) { return b.pick.title == name; });
            EXPECT_NE(box, out.boxes.end()) << name;
            return Vec3{(box->min.x + box->max.x) / 2, 0, (box->min.z + box->max.z) / 2};
        };
        auto nearX = [](float x, float ax) { return std::fabs(x - ax) < 0.08f; };
        auto antennas = [&](const Vec3& at) {
            std::vector<const BlockInstance*> bars;
            for (const BlockInstance& b : out.blocks)
            {
                if (nearX(b.position[0], at.x) && std::fabs(b.scale[0] - AntennaWidth) < 0.01f && std::fabs(b.scale[2] - AntennaWidth) < 0.01f)
                {
                    bars.push_back(&b);
                }
            }
            return bars;
        };
        auto bead = [&](const Vec3& at) -> const BlockInstance* {
            for (const BlockInstance& b : out.blocks)
            {
                if (nearX(b.position[0], at.x) && std::fabs(b.scale[0] - Bead) < 0.01f && std::fabs(b.scale[1] - Bead) < 0.01f &&
                    std::fabs(b.scale[2] - Bead) < 0.01f)
                {
                    return &b;
                }
            }
            return nullptr;
        };
        auto lamp = [&](const Vec3& at) -> const BlockInstance* {
            for (const BlockInstance& b : out.blocks)
            {
                if (nearX(b.position[0], at.x) && std::fabs(b.scale[0] - Lamp) < 0.01f && b.emissive > 0)
                {
                    return &b;
                }
            }
            return nullptr;
        };
        auto pole = [&](const Vec3& at) -> const BlockInstance* {
            for (const BlockInstance& b : out.blocks)
            {
                if (nearX(b.position[0], at.x) && std::fabs(b.position[1]) < 0.01f && std::fabs(b.scale[0] - Pole) < 0.01f)
                {
                    return &b;
                }
            }
            return nullptr;
        };
        auto nearColor = [](const BlockInstance* b, Vec3 color) {
            return std::fabs(b->color[0] - color.x) < 0.01f && std::fabs(b->color[1] - color.y) < 0.01f && std::fabs(b->color[2] - color.z) < 0.01f;
        };

        const Vec3 low24 = atName("a24low");
        const Vec3 high24 = atName("a24high");
        const auto bars24 = antennas(low24);
        ASSERT_EQ(bars24.size(), 1u);
        EXPECT_NEAR(bars24[0]->scale[1], 0.42f, 0.01f);
        EXPECT_NEAR(bars24[0]->color[0], stone.x, 0.01f);
        ASSERT_NE(bead(low24), nullptr);
        ASSERT_NE(bead(high24), nullptr);
        EXPECT_TRUE(nearColor(bead(low24), blue));
        EXPECT_TRUE(nearColor(bead(high24), blue));
        // Channel 1 and 11 on 2.4: ten steps of span/13.
        EXPECT_NEAR(bead(high24)->position[1] - bead(low24)->position[1], 10.0f * Step24, 0.01f);
        EXPECT_EQ(antennas(high24).size(), 1u);

        const Vec3 low5 = atName("a5low");
        const Vec3 high5 = atName("a5high");
        ASSERT_EQ(antennas(low5).size(), 2u);
        EXPECT_NEAR(antennas(low5)[0]->scale[1], 0.28f, 0.01f);
        ASSERT_NE(bead(low5), nullptr);
        ASSERT_NE(bead(high5), nullptr);
        EXPECT_TRUE(nearColor(bead(low5), gold));
        EXPECT_TRUE(nearColor(bead(high5), gold));
        // Channel 36 and 165 on 5: 129 steps of span/154.
        EXPECT_NEAR(bead(high5)->position[1] - bead(low5)->position[1], 129.0f * Step5, 0.01f);

        const Vec3 low6 = atName("a6low");
        const Vec3 high6 = atName("a6high");
        ASSERT_EQ(antennas(low6).size(), 3u);
        EXPECT_NEAR(antennas(low6)[0]->scale[1], 0.18f, 0.01f);
        ASSERT_NE(bead(low6), nullptr);
        ASSERT_NE(bead(high6), nullptr);
        EXPECT_TRUE(nearColor(bead(low6), gold));
        EXPECT_TRUE(nearColor(bead(high6), gold));
        // Channel 1 and 233 on 6: the full ladder; a 2.4 step is 232/13 times a 6 GHz step.
        EXPECT_NEAR(bead(high6)->position[1] - bead(low6)->position[1], ChannelSpan, 0.01f);
        EXPECT_NEAR(Step24 / Step6, 232.0f / 13.0f, 0.01f);
        EXPECT_NEAR(bead(high6)->position[1], BeadFloor + ChannelSpan, 0.01f);
        // Every pole is at least the full ladder, so the high bead sits on it.
        for (const char* name : {"a24low", "a24high", "a5low", "a5high", "a6low", "a6high", "unknown", "open24", "weak24"})
        {
            EXPECT_GE(pole(atName(name))->scale[1], ChannelPoleMin - 0.01f) << name;
        }

        const Vec3 unknown = atName("unknown");
        EXPECT_TRUE(antennas(unknown).empty());
        EXPECT_EQ(bead(unknown), nullptr);
        ASSERT_NE(lamp(unknown), nullptr);
        EXPECT_NEAR(lamp(unknown)->color[0], ok.x, 0.01f);
        EXPECT_NEAR(lamp(unknown)->color[1], ok.y, 0.01f);
        EXPECT_NEAR(lamp(unknown)->color[2], ok.z, 0.01f);

        const Vec3 open = atName("open24");
        ASSERT_NE(lamp(open), nullptr);
        EXPECT_NEAR(lamp(open)->color[0], hot.x, 0.01f);
        EXPECT_NEAR(lamp(open)->color[1], hot.y, 0.01f);
        EXPECT_NEAR(lamp(open)->color[2], hot.z, 0.01f);

        // Same channel, different signal: the bead stays put while the pole grows.
        const Vec3 weak24 = atName("weak24");
        ASSERT_NE(bead(weak24), nullptr);
        EXPECT_NEAR(bead(weak24)->position[1], bead(low24)->position[1], 0.01f);
        EXPECT_LT(pole(weak24)->scale[1], pole(low24)->scale[1]);

        // Signal height is the same on every equal-strength pole in this scan.
        const float signal = pole(low24)->scale[1];
        for (const char* name : {"a24high", "a5low", "a5high", "a6low", "a6high", "unknown", "open24"})
        {
            EXPECT_NEAR(pole(atName(name))->scale[1], signal, 0.01f) << name;
        }
        // The pick box lifts with a tall 2.4 GHz antenna above a short 6 GHz one.
        EXPECT_GT(out.boxes[std::find_if(out.boxes.begin(), out.boxes.end(), [](const LandBox& b) { return b.pick.title == "a24low"; }) - out.boxes.begin()].max.y,
            out.boxes[std::find_if(out.boxes.begin(), out.boxes.end(), [](const LandBox& b) { return b.pick.title == "a6low"; }) - out.boxes.begin()].max.y);
    }

    TEST(NeighbourParts, TheDevicesOnOurWifiAndThisPadAreWiredToItsMast)
    {
        Fixture f;
        NeighboursPart part;
        part.SetDevices(SomeDevices());
        WifiScan scan;
        scan.networks = {{"Home", 97, 2457, "WPA2", true, "wlan0", 2}};
        part.SetWifi(scan);
        const LandGeometry out = f.Build(part);
        const District& d = f.context.district;
        const float busZ = NeighbourBusZ(d);
        auto vertical = [&](float x, float z0, float z1) {
            return std::any_of(out.flows.begin(), out.flows.end(), [&](const FlowInstance& flow) {
                const float fx0 = flow.segment[0], fz0 = flow.segment[1], fx1 = flow.segment[2], fz1 = flow.segment[3];
                return std::fabs(fx0 - x) < 0.01f && std::fabs(fx1 - x) < 0.01f && std::min(fz0, fz1) <= std::min(z0, z1) + 0.05f &&
                       std::max(fz0, fz1) >= std::max(z0, z1) - 0.05f;
            });
        };
        // The router and the phone are on wlan0: wired; the Pi is on eth0: not.
        EXPECT_TRUE(vertical(NetworkDevicePlace(d, 0).x, LinkPostZ(d) - 0.15f, busZ));
        EXPECT_TRUE(vertical(NetworkDevicePlace(d, 1).x, LinkPostZ(d) - 0.15f, busZ));
        EXPECT_FALSE(vertical(NetworkDevicePlace(d, 2).x, LinkPostZ(d) - 0.15f, busZ));
        // The mast joins the trunk, and this pad's trace comes straight back down the middle.
        EXPECT_TRUE(vertical(WifiMastPlace(d, 0, 1).x, busZ, WifiMastPlace(d, 0, 1).z));
        const Vec3 station = LocalStationCenter(d);
        EXPECT_TRUE(vertical(station.x, station.z - LocalScale().padDepth / 2, RiverNearEdge(d) + 1.75f));
        // Through a gap in the devices' row: no device stands on the pad trace's last leg.
        const auto leg = std::find_if(out.flows.begin(), out.flows.end(), [&](const FlowInstance& flow) {
            const float* g = flow.segment;
            return std::fabs(g[0] - g[2]) < 0.01f && std::fabs(std::min(g[1], g[3]) - busZ) < 0.05f && std::max(g[1], g[3]) > LinkPostZ(d) + 0.5f;
        });
        ASSERT_NE(leg, out.flows.end());
        for (size_t slot = 0; slot < NeighboursPart::MaxDevices; ++slot)
        {
            EXPECT_GT(std::fabs(NetworkDevicePlace(d, slot).x - leg->segment[0]), 0.3f) << slot;
        }
        // This computer's Wi-Fi card stands just behind its pad, on that trace, clear of the first row of hosts.
        const Vec3 card = WifiCardPlace(d);
        EXPECT_FLOAT_EQ(card.x, station.x);
        EXPECT_LT(card.z, station.z - LocalScale().padDepth / 2);
        EXPECT_GT(card.z, d.oz - 3.5f + 0.4f);
        const auto cardBox = std::find_if(out.boxes.begin(), out.boxes.end(), [](const LandBox& box) { return box.pick.title == "wlan0"; });
        ASSERT_NE(cardBox, out.boxes.end());
        EXPECT_NE(cardBox->pick.detail.find("On Home"), std::string::npos);
        // Not on that network any more: no bus, and no card behind the pad.
        scan.networks[0].connected = false;
        part.SetWifi(scan);
        const LandGeometry off = f.Build(part);
        EXPECT_TRUE(off.flows.empty());
        EXPECT_TRUE(std::none_of(off.boxes.begin(), off.boxes.end(), [](const LandBox& box) { return box.pick.title == "wlan0"; }));
    }

    TEST(LinksPart, ADetachedInterfaceLeavesItsPlaceOnTheBankEmpty)
    {
        Fixture f;
        LinksPart part;
        SystemSnapshot snapshot;
        snapshot.links = {{"enp3s0", true, false, 0, 0}, {"wlan0", true, false, 0, 0}, {"wg0", true, true, 0, 0}};
        f.Update(part, snapshot);
        const auto titles = [&] {
            std::vector<std::string> names;
            for (const LandBox& box : f.Build(part).boxes)
            {
                names.push_back(box.pick.title);
            }
            return names;
        };
        EXPECT_EQ(titles(), (std::vector<std::string>{"enp3s0", "wlan0", "wg0"}));
        EXPECT_TRUE(part.SetDetached("wlan0"));
        EXPECT_FALSE(part.SetDetached("wlan0"));
        EXPECT_EQ(titles(), (std::vector<std::string>{"enp3s0", "wg0"}));
        // The others keep their places.
        EXPECT_FLOAT_EQ(f.Build(part).boxes[1].pick.anchor.x, LinkPostX(f.context.district, 2));
        EXPECT_TRUE(part.SetDetached(""));
        EXPECT_EQ(titles().size(), 3u);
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

    TEST(StocksPart, StandsTwoRangesPastTheRiver)
    {
        Fixture f;
        f.context.dark = true;
        StockCharts charts;
        charts.index = {{"2024-11-20 10:00", 1, 100, 110, 90, 108}, {"2024-11-20 10:05", 2, 104, 112, 100, 110},
            {"2024-11-20 10:10", 3, 110, 111, 101, 102}};
        charts.msft = {{"2024-11-20 10:00", 1, 400, 410, 390, 395}};
        StocksPart part;
        EXPECT_TRUE(part.Set(charts));
        EXPECT_FALSE(part.Set(charts));
        const LandGeometry out = f.Build(part);

        // No island: two mountain meshes standing on the floor.
        EXPECT_TRUE(out.pads.empty());
        ASSERT_EQ(out.models.size(), 2u);
        const Vec3 center = StockRangeCenter(f.context.district);
        EXPECT_LT(center.z + StockRangeDepth / 2, RiverFarEdge(f.context.district));
        for (size_t slot = 0; slot < PeerSlots::MaxDoors; ++slot)
        {
            const Vec3 peer = IslandCenter(f.context.district, slot, PeerSlots::MaxDoors);
            EXPECT_GT(std::abs(center.z - peer.z), StockRangeDepth / 2 + IslandScale().padDepth / 2);
        }
        const ModelDrawBatch& index = out.models[0];
        const ModelDrawBatch& msft = out.models[1];
        ASSERT_EQ(index.instances.size(), 1u);
        ASSERT_EQ(msft.instances.size(), 1u);
        EXPECT_LT(index.instances[0].position[0], center.x);
        EXPECT_GT(msft.instances[0].position[0], center.x);
        EXPECT_FLOAT_EQ(index.instances[0].position[2], center.z);
        // Much larger than a pad: the ranges do not overlap, and each is wide and tall.
        EXPECT_GE(msft.instances[0].position[0] - index.instances[0].position[0], StockRangeWidth);
        EXPECT_GE(index.mesh->size.x, 20.0f);
        EXPECT_GE(index.mesh->size.y, StockPeakMax);

        // Every close is a point on the crest (z = 0), as tall as its price.
        const auto onCrest = [](const ModelMesh& mesh, float x, float y) {
            return std::any_of(mesh.vertices.begin(), mesh.vertices.end(), [&](const ModelVertex& v) {
                return std::abs(v.position[0] - x) < 1e-3f && std::abs(v.position[1] - y) < 1e-3f && std::abs(v.position[2]) < 1e-3f;
            });
        };
        const float pitch = StockRangeSpan / 3;
        for (size_t i = 0; i < charts.index.size(); ++i)
        {
            const float x = -StockRangeSpan / 2 + pitch * (static_cast<float>(i) + 0.5f);
            EXPECT_TRUE(onCrest(*index.mesh, x, StockPeakHeight(charts.index[i].close, 102, 110))) << i;
        }
        EXPECT_FLOAT_EQ(StockPeakHeight(110, 102, 110), StockPeakMax);
        EXPECT_FLOAT_EQ(StockPeakHeight(102, 102, 110), StockPeakMin);
        EXPECT_TRUE(onCrest(*msft.mesh, 0, (StockPeakMin + StockPeakMax) / 2));
        // Nothing stands taller than the tallest peak's crest along the crest line.
        for (const ModelVertex& v : index.mesh->vertices)
        {
            EXPECT_LE(v.position[1], StockPeakMax * 1.3f);
            EXPECT_GE(v.position[1], 0.0f);
        }

        // The same bars keep the same mesh, so it is sent to the GPU once.
        const LandGeometry again = f.Build(part);
        EXPECT_EQ(again.models[0].mesh, index.mesh);
        charts.msft.push_back({"2024-11-20 10:05", 2, 395, 405, 392, 401});
        EXPECT_TRUE(part.Set(charts));
        EXPECT_NE(f.Build(part).models[1].mesh, msft.mesh);
        charts.msft.pop_back();
        part.Set(charts);

        // Lit markers on the summit (the second close) and on the latest quote of each.
        const Signals& signals = SignalsFor(true);
        int ups = 0;
        int downs = 0;
        for (const BlockInstance& block : out.blocks)
        {
            const bool up = block.color[0] == signals.ok.x && block.color[1] == signals.ok.y && block.color[2] == signals.ok.z;
            const bool down = block.color[0] == signals.hot.x && block.color[1] == signals.hot.y && block.color[2] == signals.hot.z;
            ups += up ? 1 : 0;
            downs += down ? 1 : 0;
            EXPECT_GT(block.emissive, 0.0f);
        }
        EXPECT_EQ(ups, 1);
        EXPECT_EQ(downs, 2);

        int candles = 0;
        int decks = 0;
        for (const LandBox& box : out.boxes)
        {
            EXPECT_EQ(box.pick.uri, StockIslandUri);
            if (box.pick.detail.find("Open") != std::string::npos)
            {
                ++candles;
                EXPECT_GT(box.max.y, StockPeakMin);
            }
            decks += box.pick.title == "Stocks" ? 1 : 0;
        }
        EXPECT_EQ(candles, 4);
        EXPECT_EQ(decks, 2);
        ASSERT_EQ(out.labels.size(), 2u);
        EXPECT_NE(out.labels[0].text.find("S&P 500"), std::string::npos);
        EXPECT_NE(out.labels[0].text.find(FormatQuote(charts.index.back().close)), std::string::npos);
        EXPECT_NE(out.labels[0].text.find(FormatRangeChange(charts.index.front().open, charts.index.back().close)), std::string::npos);
        EXPECT_NE(out.labels[1].text.find("MSFT"), std::string::npos);
        EXPECT_NE(out.labels[1].text.find(FormatQuote(charts.msft.back().close)), std::string::npos);
        const TextColors& labelColors = TextColorsFor(true);
        EXPECT_FLOAT_EQ(out.labels[0].color.x, labelColors.ok.x);
        EXPECT_FLOAT_EQ(out.labels[1].color.x, labelColors.alert.x);
        EXPECT_LT(out.labels[0].x, center.x);
        EXPECT_GT(out.labels[1].x, center.x);
        // In front of the foot, short of the river.
        EXPECT_GT(out.labels[0].z, center.z + StockRangeDepth / 2);
        EXPECT_LT(out.labels[0].z, RiverFarEdge(f.context.district));
    }
}
