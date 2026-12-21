#include "Apps.h"
#include "Landscape.h"
#include "parts/IslandBuilder.h"
#include "parts/PeerSlots.h"
#include "parts/PeerText.h"
#include "parts/PeersPart.h"
#include "parts/WorkersBuilder.h"
#include "Obelisk.h"
#include "River.h"
#include "ServiceModel.h"
#include "Station.h"
#include "TempDir.h"
#include "MeshLimits.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>

namespace Gibson
{
    namespace
    {
        PeerView Peer(const std::string& fingerprint, const std::string& name, PeerState state, bool paired, bool self = false)
        {
            PeerView peer;
            peer.fingerprint = fingerprint;
            peer.name = name;
            peer.state = state;
            peer.paired = paired;
            peer.self = self;
            return peer;
        }

        LandContext Context()
        {
            LandContext context;
            context.district = {0, -10, 20};
            context.hasArea = true;
            return context;
        }

        size_t Boxes(PeersPart& part, LandGeometry& out)
        {
            LandContext context = Context();
            part.Build(context, out);
            return out.boxes.size();
        }
    }

    TEST(PeersPart, ATraceRunsFromThePadToEachIslandInRightAngles)
    {
        PeersPart part;
        part.Set({Peer("a", "Me", PeerState::Online, true, true), Peer("b", "Bob", PeerState::Online, true), Peer("c", "Cy", PeerState::Online, true)});
        const auto traces = [&](bool dark) {
            LandContext context = Context();
            context.dark = dark;
            LandGeometry out;
            part.Build(context, out);
            std::vector<FlowInstance> found;
            for (const FlowInstance& flow : out.flows)
            {
                if (flow.params[1] == static_cast<float>(FlowKind::Trace))
                {
                    found.push_back(flow);
                }
            }
            return found;
        };
        // Three legs to each of the two other computers; none to this one.
        const std::vector<FlowInstance> dark = traces(true);
        ASSERT_EQ(dark.size(), 6u);
        EXPECT_EQ(traces(false).size(), 6u);
        for (const FlowInstance& leg : dark)
        {
            EXPECT_TRUE(leg.segment[0] == leg.segment[2] || leg.segment[1] == leg.segment[3]);
        }
        // Each one ends at its island's front edge, where the door is.
        for (size_t island = 0; island < 2; ++island)
        {
            const FlowInstance& last = dark[island * 3 + 2];
            const Vec3 center = IslandCenter(Context().district, island, PeerSlots::MaxDoors);
            EXPECT_FLOAT_EQ(last.segment[2], center.x);
            EXPECT_FLOAT_EQ(last.segment[3], IslandFrontEdge(center));
        }
    }

    TEST(PeersPart, ACustomIslandPlaceMovesTheDoorAndTheBus)
    {
        PeerView bob = Peer("b", "Bob", PeerState::Online, true);
        bob.address = "10.0.0.2";
        bob.hasIsland = true;
        bob.islandX = -6.5f;
        bob.islandZ = 4.0f;
        PeersPart part;
        part.Set({Peer("a", "Me", PeerState::Online, true, true), bob});
        LandContext context = Context();
        LandGeometry out;
        part.Build(context, out);
        const Vec3 center = {bob.islandX, 0, bob.islandZ};
        const BlockInstance& frame = out.blocks[0];
        EXPECT_FLOAT_EQ(frame.position[0], center.x);
        std::vector<FlowInstance> traces;
        for (const FlowInstance& flow : out.flows)
        {
            if (flow.params[1] == static_cast<float>(FlowKind::Trace))
            {
                traces.push_back(flow);
            }
        }
        ASSERT_EQ(traces.size(), 3u);
        EXPECT_FLOAT_EQ(traces[2].segment[2], center.x);
        EXPECT_FLOAT_EQ(traces[2].segment[3], IslandFrontEdge(center));
        const auto at = part.IslandOf("b", context.district);
        ASSERT_TRUE(at.has_value());
        EXPECT_FLOAT_EQ(at->x, bob.islandX);
        EXPECT_FLOAT_EQ(at->z, bob.islandZ);
    }

    TEST(PeersPart, TheFrontEdgeHasNoPlateOrDoor)
    {
        PeersPart part;
        part.Set({Peer("b", "Bob", PeerState::Online, true)});
        LandContext context = Context();
        LandGeometry out;
        part.Build(context, out);
        const Vec3 island = IslandCenter(context.district, 0, PeerSlots::MaxDoors);
        const float top = IslandScale().padHeight;
        // The first block is the pad itself, and nothing else lies along its front edge.
        const BlockInstance& pad = out.blocks[0];
        EXPECT_FLOAT_EQ(pad.position[0], island.x);
        EXPECT_FLOAT_EQ(pad.scale[0], IslandScale().padWidth);
        (void)top;
        for (const BlockInstance& block : out.blocks)
        {
            const bool alongEdge = std::fabs(block.position[2] + block.scale[2] / 2 - IslandFrontEdge(island)) < 0.02f && block.scale[0] > IslandScale().padWidth - 1.5f &&
                block.scale[0] < IslandScale().padWidth - 0.1f;
            EXPECT_FALSE(alongEdge);
        }
    }

    TEST(PeersPart, AnIslandsRimShinesAroundItsDeck)
    {
        PeersPart part;
        part.Set({Peer("b", "Bob", PeerState::Online, true)});
        for (bool dark : {true, false})
        {
            LandContext context = Context();
            context.dark = dark;
            LandGeometry out;
            part.Build(context, out);
            // The pad stands on the floor and shines; the deck lies flush with its top.
            const float top = IslandScale().padHeight;
            const auto pad = std::find_if(out.blocks.begin(), out.blocks.end(), [](const BlockInstance& b) { return b.position[1] == 0 && b.emissive >= 0.5f; });
            ASSERT_NE(pad, out.blocks.end());
            const auto deck = std::find_if(out.blocks.begin(), out.blocks.end(), [&](const BlockInstance& b) {
                return std::fabs(b.position[1] + b.scale[1] - top) < 0.002f && b.scale[0] < pad->scale[0] && b.scale[0] > pad->scale[0] - 0.5f;
            });
            EXPECT_NE(deck, out.blocks.end());
        }
    }

    TEST(PeersPart, OwnDoorFirstThenPairedThenUnpaired)
    {
        const std::vector<std::string> order = PeersPart::Order({Peer("c", "Zed", PeerState::Unpaired, false), Peer("b", "Bob", PeerState::Online, true),
            Peer("a", "Me", PeerState::Online, true, true), Peer("d", "Amy", PeerState::Off, true)});
        EXPECT_EQ(order, (std::vector<std::string>{"a", "d", "b", "c"}));
    }

    TEST(PeersPart, ADoorKeepsItsPlaceWhenOthersAppear)
    {
        PeersPart part;
        part.Set({Peer("a", "Me", PeerState::Online, true, true), Peer("b", "Bob", PeerState::Online, true)});
        part.Set({Peer("a", "Me", PeerState::Online, true, true), Peer("c", "Amy", PeerState::Online, true), Peer("b", "Bob", PeerState::Online, true)});
        // This computer takes no place.
        EXPECT_EQ(part.Slots()[0], "b");
        EXPECT_EQ(part.Slots()[1], "c");
    }

    TEST(PeersPart, OnlyEightIslands)
    {
        PeersPart part;
        std::vector<PeerView> peers;
        for (int i = 0; i < 12; ++i)
        {
            peers.push_back(Peer(std::string(1, static_cast<char>('a' + i)), "P" + std::to_string(i), PeerState::Online, true));
        }
        part.Set(peers);
        LandGeometry out;
        Boxes(part, out);
        size_t islands = 0;
        for (int i = 0; i < 12; ++i)
        {
            islands += std::count_if(out.boxes.begin(), out.boxes.end(), [&](const LandBox& box) { return box.pick.title == "P" + std::to_string(i); });
        }
        EXPECT_EQ(islands, PeersPart::MaxDoors);
    }

    TEST(PeersPart, AnOffComputerIsGreyAndSaysSo)
    {
        PeersPart part;
        PeerView off = Peer("b", "Bob", PeerState::Off, true);
        off.stats.known = true;
        off.stats.cpuPercent = 90;
        PeerView on = Peer("c", "Amy", PeerState::Online, true);
        on.stats.known = true;
        on.stats.cpuPercent = 90;
        on.stats.memTotal = 100;
        on.stats.memUsed = 50;

        LandGeometry offOut;
        part.Set({off});
        Boxes(part, offOut);
        LandGeometry onOut;
        PeersPart other;
        other.Set({on});
        Boxes(other, onOut);

        // The pad, the first block, is stone while it is off and lit while it is online.
        ASSERT_FALSE(offOut.blocks.empty());
        ASSERT_FALSE(onOut.blocks.empty());
        EXPECT_NE(std::memcmp(&offOut.blocks[0], &onOut.blocks[0], sizeof(offOut.blocks[0])), 0);
        const auto turnedOff = std::find_if(offOut.labels.begin(), offOut.labels.end(), [](const LandLabel& l) { return l.text == "(turned off)"; });
        EXPECT_NE(turnedOff, offOut.labels.end());
        EXPECT_NE(offOut.boxes[0].pick.detail.find("(turned off)"), std::string::npos);
        // Always addressable, so the island can be dragged even while it is off.
        EXPECT_FALSE(offOut.boxes[0].pick.uri.empty());
        EXPECT_FALSE(onOut.boxes[0].pick.uri.empty());
    }

    TEST(PeersPart, AComputerBeingUpdatedSaysSoAndItsPadChanges)
    {
        PeerView plain = Peer("b", "Bob", PeerState::Online, true);
        PeerView sending = plain;
        sending.updateSending = true;
        PeerView building = plain;
        building.gen.running = true;
        building.gen.worker = UpdateWorkerName;
        EXPECT_FALSE(PeerUpdating(plain));
        EXPECT_TRUE(PeerUpdating(sending));
        EXPECT_TRUE(PeerUpdating(building));

        const auto labelsOf = [](const PeerView& peer) {
            PeersPart part;
            part.Set({peer});
            LandGeometry out;
            Boxes(part, out);
            return out;
        };
        const LandGeometry still = labelsOf(plain);
        const LandGeometry going = labelsOf(sending);
        const auto has = [](const LandGeometry& out, const std::string& text) {
            return std::any_of(out.labels.begin(), out.labels.end(), [&](const LandLabel& l) { return l.text == text; });
        };
        EXPECT_TRUE(has(going, "Sending Gibson…"));
        EXPECT_FALSE(has(still, "Sending Gibson…"));
        EXPECT_TRUE(has(labelsOf(building), "Updating Gibson…"));
        // The pad's own rim carries it (the first block); no bar is added.
        ASSERT_EQ(still.blocks.size(), going.blocks.size());
        EXPECT_NE(std::memcmp(&still.blocks[0], &going.blocks[0], sizeof(still.blocks[0])), 0);
    }

    TEST(PeersPart, TheUpdateGlowBreathesBetweenAThirdAndFull)
    {
        float low = 1, high = 0;
        for (float now = 0; now < 3.2f; now += 0.05f)
        {
            low = std::min(low, UpdatePulse(now));
            high = std::max(high, UpdatePulse(now));
        }
        EXPECT_NEAR(low, 0.35f, 0.01f);
        EXPECT_NEAR(high, 1.0f, 0.01f);
    }

    TEST(PeersPart, TheNameIsOneUprightBannerAndNotAFloorLabel)
    {
        PeerView bob = Peer("b", "Bob", PeerState::Online, true);
        PeersPart part;
        part.Set({bob});
        LandGeometry out;
        Boxes(part, out);
        int named = 0;
        for (const LandLabel& label : out.labels)
        {
            if (label.text == "Bob")
            {
                ++named;
                EXPECT_TRUE(label.upright);
                EXPECT_GE(label.height, 0.4f);
            }
        }
        EXPECT_EQ(named, 1);
    }

    TEST(PeersPart, TheTemperatureColumnRisesWithHeatAndIsEmptyWhenUnknown)
    {
        const auto build = [](int celsius) {
            PeerView bob = Peer("b", "Bob", PeerState::Online, true);
            bob.stats.known = true;
            bob.celsius = celsius;
            PeersPart part;
            part.Set({bob});
            LandGeometry out;
            Boxes(part, out);
            return out;
        };
        const auto detailOf = [](const LandGeometry& out) {
            for (const LandBox& box : out.boxes)
            {
                if (box.pick.title.find("CPU temperature") != std::string::npos)
                {
                    return box.pick.detail;
                }
            }
            return std::string("missing");
        };
        const LandGeometry unknown = build(0), warm = build(60), hot = build(95);
        EXPECT_NE(detailOf(unknown).find("No temperature"), std::string::npos);
        EXPECT_NE(detailOf(warm).find("60"), std::string::npos);
        ASSERT_EQ(warm.blocks.size(), unknown.blocks.size());
        EXPECT_NE(std::memcmp(warm.blocks.data(), unknown.blocks.data(), warm.blocks.size() * sizeof(warm.blocks[0])), 0);
        EXPECT_GT(hot.blocks.size(), warm.blocks.size());
        PeersPart part;
        PeerView bob = Peer("b", "Bob", PeerState::Online, true);
        bob.celsius = 95;
        part.Set({bob});
        LandContext context;
        context.hasArea = true;
        EXPECT_TRUE(part.ChangesOverTime(context, 0));
    }

    TEST(PeersPart, ThePortPlatesStandOnTheFrontEdgeAndKeepClearOfTheScreen)
    {
        const StationScale scale = IslandScale();
        const Vec3 center{0, 0, 10};
        for (size_t count : {1u, 4u, 8u})
        {
            for (size_t i = 0; i < count; ++i)
            {
                const Vec3 plate = IslandPortPlace(center, i, count, false);
                EXPECT_NEAR(plate.z, center.z + scale.padDepth / 2, 0.2f);
                EXPECT_LT(plate.z, center.z + scale.padDepth / 2);
                EXPECT_LT(std::fabs(plate.x - center.x), scale.padWidth / 2);
            }
        }
        // The screen stands right of the middle on the same edge: the row ends before it.
        EXPECT_LT(IslandPortPlace(center, 7, 8, true).x, IslandPortPlace(center, 7, 8, false).x);
        EXPECT_LT(IslandPortPlace(center, 7, 8, true).x, center.x + 1.3f);
        EXPECT_LT(IslandPlugPlace(center).x, center.x);
    }

    TEST(PeersPart, ThereIsNoDoorAndDraggingFilesOverThePadLightsAFrameAroundIt)
    {
        PeerView bob = Peer("b", "Bob", PeerState::Online, true);
        const auto build = [&](bool dropping) {
            PeersPart part;
            part.Set({bob});
            if (dropping)
            {
                part.SetDrop("b", true, "Drop to send");
            }
            LandGeometry out;
            Boxes(part, out);
            return out;
        };
        const LandGeometry still = build(false), over = build(true);
        EXPECT_EQ(over.blocks.size(), still.blocks.size() + 4);
        const auto hint = std::any_of(over.labels.begin(), over.labels.end(), [](const LandLabel& l) { return l.text == "Drop to send"; });
        EXPECT_TRUE(hint);
        // Nothing but the pad answers to the computer's address on the front edge any more: the old door was 1.3 wide and 1 tall.
        for (const LandBox& box : still.boxes)
        {
            EXPECT_FALSE(box.max.y - box.min.y > 0.9f && box.max.x - box.min.x > 1.25f && box.max.x - box.min.x < 1.35f);
        }
    }

    TEST(PeersPart, AnotherComputerIsAnIslandWithPrismMemoryAndDisks)
    {
        PeerView bob = Peer("b", "Bob", PeerState::Online, true);
        bob.stats.known = true;
        bob.stats.cpuPercent = 35;
        bob.stats.cores = 8;
        bob.stats.memUsed = 4e9;
        bob.stats.memTotal = 16e9;
        bob.stats.disks = {{"/", 50e9, 100e9}, {"/home", 90e9, 100e9}, {"/data", 10e9, 100e9}, {"/boot", 1e9, 2e9}, {"/mnt", 20e9, 100e9}};
        bob.stats.ports = {{22, PortListening}};
        PeersPart part;
        part.Set({Peer("a", "Me", PeerState::Online, true, true), bob});
        LandGeometry out;
        Boxes(part, out);
        const auto titled = [&](const std::string& title) {
            return std::find_if(out.boxes.begin(), out.boxes.end(), [&](const LandBox& box) { return box.pick.title == title; });
        };
        ASSERT_NE(titled("Bob · CPU"), out.boxes.end());
        EXPECT_NE(titled("Bob · CPU")->pick.detail.find("CPU 35% of 8 cores"), std::string::npos);
        ASSERT_NE(titled("Bob · Memory"), out.boxes.end());
        EXPECT_NE(titled("Bob · Memory")->pick.detail.find("of"), std::string::npos);
        // The fullest disks first, no more than the cap.
        ASSERT_NE(titled("Bob · /home"), out.boxes.end());
        EXPECT_NE(titled("Bob · /boot"), out.boxes.end());
        EXPECT_EQ(titled("Bob · /data"), out.boxes.end());
        EXPECT_EQ(titled("Bob · /mnt"), out.boxes.end());
        ASSERT_NE(titled("Bob · Port 22"), out.boxes.end());
        // Every piece of the island (its port plates too), and the door, answer to the same address.
        for (const LandBox& box : out.boxes)
        {
            if (box.pick.title.find("Bob") == 0)
            {
                EXPECT_EQ(box.pick.uri, ShareScheme + std::string("b")) << box.pick.title;
            }
        }
        // Your own computer has a door only.
        EXPECT_EQ(titled("Me · CPU"), out.boxes.end());
    }

    TEST(PeersPart, AnIslandShowsVideoWhenThePeerReportsIt)
    {
        PeerView bob = Peer("b", "Bob", PeerState::Online, true);
        bob.stats.known = true;
        bob.stats.gpus = {{"RTX", 2e9, 8e9}};
        PeersPart part;
        part.Set({bob});
        LandGeometry out;
        Boxes(part, out);
        const auto titled = [&](const std::string& title) {
            return std::find_if(out.boxes.begin(), out.boxes.end(), [&](const LandBox& box) { return box.pick.title == title; });
        };
        // Named after its card, with what it holds.
        ASSERT_NE(titled("Bob · RTX"), out.boxes.end());
        EXPECT_EQ(titled("Bob · RTX")->pick.detail, "2.0 GB of 8.0 GB");
    }

    TEST(PeersPart, AnIslandShowsEachOfItsNetworkInterfaces)
    {
        PeerView conan = Peer("c", "Conan", PeerState::Online, true);
        conan.stats.known = true;
        conan.stats.disks = {{"/", 1, 2}, {"/home", 1, 2}, {"/data", 1, 2}};
        conan.links = {{"enp2s0", "192.168.50.178", 'e', true}, {"wlp8s0", "192.168.50.141", 'w', true}, {"wg0", "", 'v', false}};
        PeersPart part;
        part.Set({conan});
        LandGeometry out;
        Boxes(part, out);
        const auto titled = [&](const std::string& title) {
            return std::find_if(out.boxes.begin(), out.boxes.end(), [&](const LandBox& box) { return box.pick.title == title; });
        };
        const auto wired = titled("Conan · enp2s0");
        const auto wifi = titled("Conan · wlp8s0");
        const auto vpn = titled("Conan · wg0");
        ASSERT_NE(wired, out.boxes.end());
        ASSERT_NE(wifi, out.boxes.end());
        ASSERT_NE(vpn, out.boxes.end());
        EXPECT_EQ(wired->pick.detail, "Wired · up\n192.168.50.178");
        EXPECT_EQ(wifi->pick.detail, "Wi-Fi · up\n192.168.50.141");
        EXPECT_EQ(vpn->pick.detail, "VPN · down");
        // The Wi-Fi card's antenna stands taller.
        EXPECT_GT(wifi->max.y, wired->max.y);
        // A column along the pad's right side, back to front, clear of the disks and on the pad.
        EXPECT_LT(wired->max.z, wifi->min.z);
        const auto disk = titled("Conan · /data");
        ASSERT_NE(disk, out.boxes.end());
        // The pad's box is the widest of those named after the computer (the door's is another).
        auto pad = out.boxes.end();
        for (auto it = out.boxes.begin(); it != out.boxes.end(); ++it)
        {
            if (it->pick.title == "Conan" && (pad == out.boxes.end() || it->max.x - it->min.x > pad->max.x - pad->min.x))
            {
                pad = it;
            }
        }
        ASSERT_NE(pad, out.boxes.end());
        for (const auto& link : {wired, wifi, vpn})
        {
            EXPECT_GT(link->min.x, disk->max.x);
            EXPECT_LT(link->max.x, pad->max.x);
            EXPECT_GT(link->min.z, pad->min.z);
            EXPECT_LT(link->max.z, pad->max.z);
        }
    }

    TEST(PeersPart, InLowPowerModeIslandsLeaveTheirInterfacesOut)
    {
        PeerView conan = Peer("c", "Conan", PeerState::Online, true);
        conan.stats.known = true;
        conan.links = {{"enp2s0", "192.168.50.178", 'e', true}, {"wlp8s0", "192.168.50.141", 'w', true}};
        PeersPart part;
        part.Set({conan});
        LandContext context = Context();
        context.lowPower = true;
        LandGeometry out;
        part.Build(context, out);
        EXPECT_TRUE(std::none_of(out.boxes.begin(), out.boxes.end(), [](const LandBox& box) { return box.pick.title.find("enp2s0") != std::string::npos; }));
        EXPECT_TRUE(std::any_of(out.boxes.begin(), out.boxes.end(), [](const LandBox& box) { return box.pick.title == "Conan · CPU"; }));
    }

    TEST(PeersPart, AnIslandShowsATankForEachOfTwoGpus)
    {
        PeerView bob = Peer("b", "Bob", PeerState::Online, true);
        bob.stats.known = true;
        bob.stats.gpus = {{"Radeon AI PRO R9700", 9e9, 32e9}, {"Radeon 610M", 3e8, 2e9}, {"third", 1, 2}};
        PeersPart part;
        part.Set({bob});
        LandGeometry out;
        Boxes(part, out);
        const auto titled = [&](const std::string& title) {
            return std::find_if(out.boxes.begin(), out.boxes.end(), [&](const LandBox& box) { return box.pick.title == title; });
        };
        // Each named after its card.
        const auto big = titled("Bob · Radeon AI PRO R9700");
        const auto small = titled("Bob · Radeon 610M");
        ASSERT_NE(big, out.boxes.end());
        ASSERT_NE(small, out.boxes.end());
        EXPECT_EQ(titled("Bob · Video 1"), out.boxes.end());
        // Side by side, the second further out from the memory; the third has no room.
        EXPECT_LT(small->max.x, big->min.x);
        EXPECT_EQ(titled("Bob · third"), out.boxes.end());
        // Two of the same card are told apart; a card with no name is "Video".
        EXPECT_EQ(VideoTitle({{"RTX 4090", 1, 2}, {"RTX 4090", 1, 2}}, 0), "RTX 4090 (1)");
        EXPECT_EQ(VideoTitle({{"RTX 4090", 1, 2}, {"RTX 4090", 1, 2}}, 1), "RTX 4090 (2)");
        EXPECT_EQ(VideoTitle({{"", 1, 2}}, 0), "Video");
        EXPECT_EQ(VideoTitle({{"A", 1, 2}, {"", 1, 2}}, 1), "Video 2");
    }

    TEST(PeersPart, AnIslandOfAComputerThatToldNothingHasNoDiskBlocks)
    {
        PeersPart part;
        part.Set({Peer("b", "Bob", PeerState::Online, true)});
        LandGeometry out;
        Boxes(part, out);
        EXPECT_EQ(std::count_if(out.boxes.begin(), out.boxes.end(), [](const LandBox& box) { return box.pick.title.find("Bob · /") == 0; }), 0);
        EXPECT_NE(std::find_if(out.boxes.begin(), out.boxes.end(), [](const LandBox& box) { return box.pick.title == "Bob · CPU"; }), out.boxes.end());
    }

    TEST(PeersPart, ThisComputerHasNoDoorOrIsland)
    {
        PeersPart part;
        part.Set({Peer("a", "Me", PeerState::Online, true, true)});
        LandGeometry out;
        Boxes(part, out);
        EXPECT_TRUE(out.boxes.empty());
        EXPECT_TRUE(out.blocks.empty());
        EXPECT_TRUE(out.labels.empty());
    }

    TEST(PeersPart, APairedComputerShowsItsAddressAndWiresEndAtItsIsland)
    {
        PeerView bob = Peer("b", "Bob", PeerState::Online, true);
        bob.address = "192.168.1.20";
        PeerView stranger = Peer("c", "Amy", PeerState::Unpaired, false);
        stranger.address = "192.168.1.21";
        EXPECT_NE(PeerDetail(bob, 0).find("192.168.1.20"), std::string::npos);
        EXPECT_EQ(PeerDetail(stranger, 0).find("192.168.1.21"), std::string::npos);

        PeersPart part;
        part.Set({Peer("a", "Me", PeerState::Online, true, true), bob});
        const District district{0, -10, 20};
        const auto anchors = part.WireAnchors(district);
        ASSERT_EQ(anchors.size(), 1u);
        ASSERT_EQ(anchors.count("192.168.1.20"), 1u);
        EXPECT_LT(anchors.at("192.168.1.20").z, district.oz - 10);
        EXPECT_GT(IslandFrontEdge(anchors.at("192.168.1.20")), RiverNearEdge(district));
    }

    TEST(PeersPart, IslandsStayInFrontOfTheRiverWhenTheDistrictMovesBack)
    {
        PeerView bob = Peer("b", "Bob", PeerState::Online, true);
        bob.address = "192.168.1.20";
        PeersPart part;
        part.Set({bob});

        const District near{0, -10, 20};
        const District farBack{0, -25, 20};
        LandContext context;
        context.hasArea = true;
        context.district = farBack;
        LandGeometry out;
        part.Build(context, out);

        const Vec3 center = IslandCenter(farBack, 0, PeerSlots::MaxDoors);
        const float front = IslandFrontEdge(center);
        const float nearFront = IslandFrontEdge(IslandCenter(near, 0, PeerSlots::MaxDoors));
        EXPECT_GT(front, RiverNearEdge(farBack));
        EXPECT_LT(front, nearFront);
    }

    TEST(PeersPart, HoverTextHasTheNumbers)
    {
        PeerView peer = Peer("b", "Bob", PeerState::Online, true);
        peer.stats.known = true;
        peer.stats.cpuPercent = 35;
        peer.stats.cores = 8;
        peer.stats.memTotal = 16e9;
        peer.stats.memUsed = 4e9;
        peer.stats.disks.push_back({"/", 100e9, 500e9});
        const std::string detail = PeerDetail(peer, 0);
        EXPECT_NE(detail.find("CPU 35% of 8 cores"), std::string::npos);
        EXPECT_NE(detail.find("Memory 4.0 GB of 16 GB"), std::string::npos);
        EXPECT_NE(detail.find("/ 100 GB of 500 GB"), std::string::npos);
    }

    TEST(PeersPart, AnUnpairedDoorSaysToPair)
    {
        const std::string detail = PeerDetail(Peer("c", "Zed", PeerState::Unpaired, false), 0);
        EXPECT_NE(detail.find("Not paired"), std::string::npos);
        EXPECT_NE(detail.find("pair"), std::string::npos);
    }

    TEST(PeersPart, ADragOverADoorLightsOnlyThatDoor)
    {
        PeersPart part;
        part.Set({Peer("a", "Me", PeerState::Online, true, true), Peer("b", "Bob", PeerState::Online, true), Peer("c", "Amy", PeerState::Online, true)});
        LandGeometry calm;
        Boxes(part, calm);
        EXPECT_TRUE(part.SetDrop("b", true, "Send 3 files"));
        EXPECT_FALSE(part.SetDrop("b", true, "Send 3 files"));
        LandGeometry lit;
        Boxes(part, lit);
        const auto hint = std::find_if(lit.labels.begin(), lit.labels.end(), [](const LandLabel& l) { return l.text == "Send 3 files"; });
        EXPECT_NE(hint, lit.labels.end());
        EXPECT_EQ(std::count_if(lit.labels.begin(), lit.labels.end(), [](const LandLabel& l) { return l.text == "Send 3 files"; }), 1);
        EXPECT_FALSE(std::memcmp(calm.blocks.data(), lit.blocks.data(), calm.blocks.size() * sizeof(calm.blocks[0])) == 0);
        part.SetDrop({}, false, {});
        LandGeometry again;
        Boxes(part, again);
        ASSERT_EQ(again.blocks.size(), calm.blocks.size());
        EXPECT_EQ(std::memcmp(calm.blocks.data(), again.blocks.data(), calm.blocks.size() * sizeof(calm.blocks[0])), 0);
    }

    TEST(PeersPart, ARefusedDoorSaysWhy)
    {
        PeersPart part;
        part.Set({Peer("c", "Zed", PeerState::Unpaired, false)});
        part.SetDrop("c", false, "Pair first");
        LandGeometry out;
        Boxes(part, out);
        EXPECT_NE(std::find_if(out.labels.begin(), out.labels.end(), [](const LandLabel& l) { return l.text == "Pair first"; }), out.labels.end());
    }

    TEST(PeersPart, TheQueueShowsOnTheDoorAndInTheHoverCard)
    {
        PeersPart part;
        PeerView peer = Peer("b", "Bob", PeerState::Online, true);
        peer.progress = 0.4f;
        peer.progressNote = "photo.jpg";
        peer.filesDone = 2;
        peer.filesTotal = 8;
        peer.queued = 5;
        peer.waiting = {"a.txt", "b.txt", "docs and 3 more"};
        part.Set({peer});
        LandGeometry out;
        Boxes(part, out);
        EXPECT_NE(std::find_if(out.labels.begin(), out.labels.end(), [](const LandLabel& l) { return l.text.find("Sending 3 of 8") == 0; }), out.labels.end());
        const std::string detail = out.boxes[0].pick.detail;
        EXPECT_NE(detail.find("Sending 3 of 8 · 40%"), std::string::npos);
        EXPECT_NE(detail.find("photo.jpg"), std::string::npos);
        EXPECT_NE(detail.find("Waiting: a.txt; b.txt; docs and 3 more;"), std::string::npos);
        EXPECT_NE(detail.find("and 2 more drops"), std::string::npos);

        PeersPart idle;
        PeerView quiet = peer;
        quiet.queued = 0;
        quiet.waiting.clear();
        idle.Set({quiet});
        LandGeometry quietOut;
        Boxes(idle, quietOut);
        // The waiting drops are bricks in a pile, in a color of their own; none when nothing waits.
        const auto bricks = [](const LandGeometry& geometry) {
            int count = 0;
            for (const BlockInstance& block : geometry.blocks)
            {
                count += block.scale[1] == QueueBrickHeight && block.color[0] == FileBrickColor().x && block.color[1] == FileBrickColor().y ? 1 : 0;
            }
            return count;
        };
        EXPECT_EQ(bricks(out), 5);
        EXPECT_EQ(bricks(quietOut), 0);
        const auto pile = std::find_if(out.boxes.begin(), out.boxes.end(), [](const LandBox& box) { return box.pick.title == "Queue"; });
        ASSERT_NE(pile, out.boxes.end());
        EXPECT_NE(pile->pick.detail.find("a.txt · waiting to send"), std::string::npos) << pile->pick.detail;
        // A computer with no worker figure has the pile on its island's own menu.
        EXPECT_EQ(pile->pick.uri, ShareScheme + peer.fingerprint);
    }

    TEST(PeersPart, AFileOnItsWayIsAWorkerAtWorkWithItsBar)
    {
        PeerView peer = Peer("b", "Bob", PeerState::Online, true);
        peer.progress = 0.4f;
        peer.transfer.running = true;
        peer.transfer.label = "Sending photo.jpg";
        peer.transfer.progress = 0.4f;
        peer.transfer.worker = TransferWorkerName;
        const std::vector<PadFigure> figures = PadFigures(peer);
        ASSERT_EQ(figures.size(), 1u);
        EXPECT_EQ(figures[0].worker, TransferWorkerName);
        EXPECT_EQ(figures[0].uri, ShareScheme + peer.fingerprint);
        EXPECT_TRUE(AnyWorkerBusy(peer));
        PeersPart part;
        part.Set({peer});
        LandGeometry out;
        Boxes(part, out);
        EXPECT_NE(std::find_if(out.labels.begin(), out.labels.end(), [](const LandLabel& l) { return l.text == "40%"; }), out.labels.end());
        EXPECT_NE(std::find_if(out.boxes.begin(), out.boxes.end(), [](const LandBox& box) { return box.pick.title == "Sending photo.jpg"; }), out.boxes.end());
    }

    TEST(PeersPart, AJobThereShowsOnTheDoorAndInTheHoverCard)
    {
        PeerView peer = Peer("b", "Hunyuan", PeerState::Online, true);
        PeersPart plain;
        plain.Set({peer});
        LandGeometry plainOut;
        Boxes(plain, plainOut);

        peer.gen.running = true;
        peer.gen.label = "lifter-v3";
        peer.gen.progress = 0.25f;
        peer.gen.message = "step 15000/60000";
        peer.gen.elapsed = 600;
        PeersPart part;
        part.Set({peer});
        LandGeometry out;
        Boxes(part, out);
        EXPECT_NE(std::find_if(out.labels.begin(), out.labels.end(), [](const LandLabel& l) { return l.text == "Generating 25% · lifter-v3"; }), out.labels.end());
        // No bar on the pad: the worker figure shows the job's progress.
        EXPECT_EQ(out.blocks.size(), plainOut.blocks.size());
        const std::string detail = out.boxes[0].pick.detail;
        EXPECT_NE(detail.find("Generating 25% · lifter-v3 · running 10m, about 30m left"), std::string::npos) << detail;
        EXPECT_NE(detail.find("\nstep 15000/60000"), std::string::npos) << detail;
        EXPECT_EQ(detail.find("waiting"), std::string::npos) << detail;

        // Detached jobs waiting behind it are counted.
        peer.gen.queued = 2;
        PeersPart line;
        line.Set({peer});
        LandGeometry lineOut;
        Boxes(line, lineOut);
        EXPECT_NE(lineOut.boxes[0].pick.detail.find("running 10m, about 30m left · 2 more waiting"), std::string::npos) << lineOut.boxes[0].pick.detail;
        peer.gen.queued = 0;

        // Several jobs side by side: counted on the door, each on the hover card, the bar for them all.
        PeerGenJob render;
        render.running = true;
        render.label = "render";
        render.progress = 0.75f;
        render.elapsed = 60;
        peer.otherGen = {render};
        PeersPart several;
        several.Set({peer});
        LandGeometry severalOut;
        Boxes(several, severalOut);
        EXPECT_NE(std::find_if(severalOut.labels.begin(), severalOut.labels.end(), [](const LandLabel& l) { return l.text == "Generating 2 jobs"; }),
            severalOut.labels.end());
        EXPECT_EQ(severalOut.blocks.size(), plainOut.blocks.size());
        EXPECT_NE(severalOut.boxes[0].pick.detail.find("Generating 2 jobs\n  lifter-v3 25% · running 10m, about 30m left\n    step 15000/60000\n  render 75% · running 1m"),
            std::string::npos) << severalOut.boxes[0].pick.detail;
        EXPECT_FLOAT_EQ(GeneratingProgress(peer), 0.5f);
        peer.otherGen.clear();

        // Files moving there take the bar and the label first; the hover card says both.
        peer.progress = 0.5f;
        PeersPart sending;
        sending.Set({peer});
        LandGeometry sendingOut;
        Boxes(sending, sendingOut);
        EXPECT_EQ(std::find_if(sendingOut.labels.begin(), sendingOut.labels.end(), [](const LandLabel& l) { return l.text.rfind("Generating", 0) == 0; }),
            sendingOut.labels.end());
        EXPECT_NE(sendingOut.boxes[0].pick.detail.find("Generating 25% · lifter-v3"), std::string::npos);
    }

    TEST(Landscape, DoorsNeedNoSnapshot)
    {
        Landscape landscape;
        Layout layout;
        layout.width = 10;
        layout.depth = 10;
        landscape.SetArea(&layout);
        landscape.SetPeers({Peer("a", "Me", PeerState::Online, true, true)});
        GlRenderer* none = nullptr;
        (void)none;
        EXPECT_TRUE(landscape.NeedsFrames(0));
    }

    TEST(PeersPart, SharedCommandsStandOnTheIslandAndAnswerToDoubleClick)
    {
        PeerView bob = Peer("b", "Bob", PeerState::Online, true);
        bob.commands = {{"3", "Build", "make -j8", "~/src"}, {"4", "", "uptime", ""}};
        PeersPart part;
        part.Set({bob});
        LandGeometry out;
        Boxes(part, out);
        const auto build = std::find_if(out.boxes.begin(), out.boxes.end(), [](const LandBox& box) { return box.pick.title == "Bob · Build"; });
        ASSERT_NE(build, out.boxes.end());
        EXPECT_EQ(build->pick.uri, std::string(RunScheme) + "b/3");
        EXPECT_NE(build->pick.detail.find("make -j8"), std::string::npos);
        EXPECT_NE(build->pick.detail.find("Double-click to run it on Bob"), std::string::npos);
        // A command with no name is called by its line.
        EXPECT_NE(std::find_if(out.boxes.begin(), out.boxes.end(), [](const LandBox& box) { return box.pick.title == "Bob · uptime"; }), out.boxes.end());

        // Out of reach, they are still there but run nothing.
        PeerView asleep = bob;
        asleep.state = PeerState::Asleep;
        PeersPart other;
        other.Set({asleep});
        LandGeometry sleeping;
        Boxes(other, sleeping);
        const auto grey = std::find_if(sleeping.boxes.begin(), sleeping.boxes.end(), [](const LandBox& box) { return box.pick.title == "Bob · Build"; });
        ASSERT_NE(grey, sleeping.boxes.end());
        EXPECT_NE(grey->pick.uri.find(RunScheme), 0u);
        EXPECT_EQ(grey->pick.detail.find("Double-click"), std::string::npos);
    }

    TEST(PeersPart, OnlyAFewCommandsStandOnAnIsland)
    {
        PeerView bob = Peer("b", "Bob", PeerState::Online, true);
        for (int i = 0; i < 12; ++i)
        {
            bob.commands.push_back({std::to_string(i), "C" + std::to_string(i), "ls", ""});
        }
        PeersPart part;
        part.Set({bob});
        LandGeometry out;
        Boxes(part, out);
        EXPECT_EQ(std::count_if(out.boxes.begin(), out.boxes.end(), [](const LandBox& box) { return box.pick.title.rfind("Bob · C", 0) == 0 && std::isdigit(static_cast<unsigned char>(box.pick.title.back())); }), 5);
    }

    TEST(PeerPorts, NumberedPlatesSitOnTheFrontEdge)
    {
        PeerView peer = Peer("a", "Bob", PeerState::Online, true);
        peer.stats.known = true;
        peer.stats.ports = {{22, PortListening}, {443, PortListening}};
        PeersPart part;
        part.Set({peer});
        LandContext context = Context();
        LandGeometry out;
        part.Build(context, out);
        const float edge = IslandFrontEdge(IslandCenter(context.district, 0, PeerSlots::MaxDoors));
        int numbers = 0;
        for (const LandLabel& label : out.labels)
        {
            if (label.text == "22" || label.text == "443")
            {
                ++numbers;
                EXPECT_LT(label.z, edge + 0.1f);
                EXPECT_GT(label.z, edge - 0.5f);
            }
        }
        EXPECT_EQ(numbers, 2);
    }

    TEST(PeerPorts, AnOnlinePeerShowsAPlatePerPortAndTheServiceIcon)
    {
        PeerView peer = Peer("a", "Bob", PeerState::Online, true);
        peer.stats.known = true;
        peer.stats.ports = {{22, PortListening}, {11434, PortListening | PortExposed}};
        ServiceCatalog catalog;
        catalog.Add(*ParseServiceSpec("id=ollama\nlabel=Ollama\nports=11434\nicon=/x/ollama.svg\n"));
        LandGeometry without;
        BuildIsland(peer, 0, 0, true, "t", "d", SignalsFor(true), true, &catalog, without);
        peer.stats.ports.clear();
        LandGeometry none;
        BuildIsland(peer, 0, 0, true, "t", "d", SignalsFor(true), true, &catalog, none);
        EXPECT_EQ(without.blocks.size() - none.blocks.size(), 4u);
        ASSERT_EQ(without.icons.size(), 1u);
        EXPECT_EQ(without.icons[0].appId, "gibson-service-ollama");
        EXPECT_FLOAT_EQ(without.icons[0].alpha, 1.0f);
        EXPECT_TRUE(none.icons.empty());
    }

    TEST(PeerPorts, AnInstalledServiceThatIsNotRunningIsDim)
    {
        PeerView peer = Peer("a", "Bob", PeerState::Online, true);
        peer.stats.known = true;
        peer.stats.ports = {{11434, PortInstalled}};
        ServiceCatalog catalog;
        catalog.Add(*ParseServiceSpec("id=ollama\nports=11434\nicon=/x/ollama.svg\n"));
        LandGeometry out;
        BuildIsland(peer, 0, 0, true, "t", "d", SignalsFor(true), true, &catalog, out);
        ASSERT_EQ(out.icons.size(), 1u);
        EXPECT_LT(out.icons[0].alpha, 1.0f);
    }

    TEST(PeerPorts, AnUnreachablePeerShowsNone)
    {
        PeerView peer = Peer("a", "Bob", PeerState::Unreachable, true);
        peer.stats.known = true;
        peer.stats.ports = {{22, PortListening}};
        LandGeometry on;
        BuildIsland(peer, 0, 0, true, "t", "d", SignalsFor(true), true, nullptr, on);
        LandGeometry off;
        BuildIsland(peer, 0, 0, false, "t", "d", SignalsFor(true), true, nullptr, off);
        EXPECT_LT(off.blocks.size(), on.blocks.size());
    }

    TEST(LocalPorts, AKnownPortShowsItsIconOverThePlate)
    {
        ServiceCatalog catalog;
        catalog.Add(*ParseServiceSpec("id=ollama\nports=11434\nicon=/x/ollama.svg\n"));
        LandGeometry out;
        BuildSockets(District{}, {"22", "11434"}, {}, true, out, &catalog);
        ASSERT_EQ(out.icons.size(), 1u);
        EXPECT_EQ(out.icons[0].file, "/x/ollama.svg");
        EXPECT_TRUE(out.icons[0].silhouette);
        const std::map<std::string, ThumbImage::Tile> tiles{{out.icons[0].appId, {0, 0, 0, 1, 1, 1}}};
        const std::vector<QuadInstance> quads = QuadsForIcons(out.icons, tiles);
        ASSERT_EQ(quads.size(), 1u);
        EXPECT_FLOAT_EQ(quads[0].billboard, SilhouetteQuad);
        EXPECT_FLOAT_EQ(quads[0].color[0], PaletteFor(true).text.x);
        EXPECT_FLOAT_EQ(quads[0].color[1], PaletteFor(true).text.y);
        EXPECT_FLOAT_EQ(quads[0].color[2], PaletteFor(true).text.z);
    }

    namespace
    {
        // A box as an OBJ: a model ServiceModel can read.
        const char* const BoxObj = "v 0 0 0\nv 1 0 0\nv 1 2 0\nv 0 2 0\nv 0 0 1\nv 1 0 1\nv 1 2 1\nv 0 2 1\n"
                                   "f 1 2 3 4\nf 5 6 7 8\nf 1 2 6 5\nf 4 3 7 8\nf 1 4 8 5\nf 2 3 7 6\n";
    }

    TEST(LocalPorts, AServiceWithAModelStandsItOnThePlateInsteadOfItsIcon)
    {
        TestSupport::TempDir dir;
        dir.MakeFile("box.obj", BoxObj);
        ServiceCatalog catalog;
        catalog.Add(*ParseServiceSpec("id=ollama\nports=11434\nicon=/x/ollama.svg\nmodel=" + (dir / "box.obj") + "\n"));
        LandGeometry out;
        BuildSockets(District{}, {"11434"}, {}, true, out, &catalog);
        EXPECT_TRUE(out.icons.empty());
        ASSERT_EQ(out.models.size(), 1u);
        ASSERT_EQ(out.models[0].instances.size(), 1u);
        const ModelMesh& mesh = *out.models[0].mesh;
        const ModelInstance& llama = out.models[0].instances[0];
        // No wider than its plate, and above it.
        EXPECT_LE(llama.scale * std::max(mesh.size.x, mesh.size.z), 0.46f + 1e-4f);
        const auto plate = std::find_if(out.boxes.begin(), out.boxes.end(), [](const LandBox& box) { return box.pick.title.find("11434") != std::string::npos; });
        ASSERT_NE(plate, out.boxes.end());
        EXPECT_GE(plate->max.y, llama.position[1] + llama.scale * mesh.size.y - 1e-4f);
        EXPECT_FLOAT_EQ(llama.tint[0], 1.0f);

        LandGeometry installed;
        BuildPortPlate(0, 0, 0.1f, 11434, PortInstalled, catalog.ForPort(11434), true, {}, installed);
        ASSERT_EQ(installed.models.size(), 1u);
        EXPECT_LT(installed.models[0].instances[0].tint[0], 1.0f);
    }

    TEST(LocalPorts, AModelThatCannotBeReadFallsBackToTheIcon)
    {
        ServiceCatalog catalog;
        catalog.Add(*ParseServiceSpec("id=ollama\nports=11434\nicon=/x/ollama.svg\nmodel=/nowhere/ollama.glb\n"));
        LandGeometry out;
        BuildSockets(District{}, {"11434"}, {}, true, out, &catalog);
        EXPECT_TRUE(out.models.empty());
        ASSERT_EQ(out.icons.size(), 1u);
        EXPECT_EQ(out.icons[0].file, "/x/ollama.svg");
    }

    TEST(LocalPorts, ShippedDnsAndPrinterStandAsModels)
    {
        const ServiceCatalog catalog = LoadServiceCatalog({GIBSON_DATA_DIR "/services"}, HostFiles());
        const ServiceSpec* dns = catalog.ForPort(53);
        const ServiceSpec* printer = catalog.ForPort(631);
        ASSERT_NE(dns, nullptr);
        ASSERT_NE(printer, nullptr);
        EXPECT_EQ(dns->label, "DNS");
        EXPECT_EQ(printer->label, "Printer");
        // LLMNR, the local network's name lookup, is DNS too.
        EXPECT_EQ(catalog.ForPort(5355), dns);
        // Their pictures stay, for when the model cannot be read.
        EXPECT_NE(dns->icon.find("dns.svg"), std::string::npos);
        EXPECT_NE(printer->icon.find("printer.svg"), std::string::npos);
        LandGeometry out;
        BuildSockets(District{}, {"53", "22", "631"}, {}, true, out, &catalog);
        EXPECT_TRUE(out.icons.empty());
        ASSERT_EQ(out.models.size(), 2u);
        EXPECT_EQ(out.models[0].mesh, ServiceModel(dns->model));
        EXPECT_EQ(out.models[1].mesh, ServiceModel(printer->model));
    }

    TEST(LocalPorts, TheShippedGlobeAndPrinterLoadWhole)
    {
        for (const char* name : {"dns.glb", "printer.glb"})
        {
            const std::shared_ptr<const ModelMesh> model = ServiceModel(std::string(GIBSON_DATA_DIR "/icons/services/") + name);
            ASSERT_TRUE(model) << name;
            EXPECT_TRUE(model->colored) << name;
            EXPECT_LE(model->indices.size() / 3, MaxModelTriangles) << name;
        }
    }

    TEST(LocalPorts, GibsonHasNoServiceEntryBecauseItHasNoPort)
    {
        // Computers reach it through ssh: nothing of Gibson's own listens, so no plate stands for it.
        const ServiceCatalog catalog = LoadServiceCatalog({GIBSON_DATA_DIR "/services"}, HostFiles());
        EXPECT_EQ(catalog.ForId("gibson"), nullptr);
        EXPECT_EQ(catalog.ForPort(41795), nullptr);
    }

    TEST(LocalPorts, HermesIsKnownByItsProcess)
    {
        const ServiceCatalog catalog = LoadServiceCatalog({GIBSON_DATA_DIR "/services"}, HostFiles());
        const ServiceSpec* hermes = catalog.ForProcess("hermes");
        ASSERT_NE(hermes, nullptr);
        EXPECT_EQ(hermes->label, "Hermes");
        EXPECT_TRUE(g_file_test(hermes->icon.c_str(), G_FILE_TEST_IS_REGULAR));
        LandGeometry out;
        // Whatever port it took, its plate is Hermes's, with its mark and not the process's own icon.
        BuildSockets(District{}, {"48577"}, {}, true, out, &catalog, {{"48577", {"hermes", {}}}});
        ASSERT_EQ(out.icons.size(), 1u);
        EXPECT_EQ(out.icons[0].appId, ServiceIconId(*hermes));
        EXPECT_TRUE(out.icons[0].silhouette);
        EXPECT_NE(out.boxes[0].pick.title.find("Hermes"), std::string::npos);
        // A port the catalog knows by number keeps that service.
        LandGeometry dns;
        BuildSockets(District{}, {"53"}, {}, true, dns, &catalog, {{"53", {"hermes", {}}}});
        EXPECT_NE(dns.boxes[0].pick.title.find("DNS"), std::string::npos);
    }

    TEST(LocalPorts, ClaudeCodeStandsAsItsModelOnAnyPortItTakes)
    {
        const ServiceCatalog catalog = LoadServiceCatalog({GIBSON_DATA_DIR "/services"}, HostFiles());
        const ServiceSpec* claude = catalog.ForProcess("claude");
        ASSERT_NE(claude, nullptr);
        EXPECT_EQ(claude->label, "Claude Code");
        const std::shared_ptr<const ModelMesh> model = ServiceModel(claude->model);
        ASSERT_TRUE(model);
        EXPECT_TRUE(model->colored);
        EXPECT_LE(model->indices.size() / 3, MaxModelTriangles);
        // Standing as drawn, a front view: wider than deep, not lying on its back.
        EXPECT_GT(model->size.y, model->size.z);
        LandGeometry out;
        BuildSockets(District{}, {"42375"}, {}, true, out, &catalog, {{"42375", {"claude", {}}}});
        EXPECT_TRUE(out.icons.empty());
        ASSERT_EQ(out.models.size(), 1u);
        EXPECT_EQ(out.models[0].mesh, model);
        EXPECT_NE(out.boxes[0].pick.title.find("Claude Code"), std::string::npos);
    }

    TEST(BuildApps, ATerminalRunningClaudeWearsItsModel)
    {
        const ServiceCatalog catalog = LoadServiceCatalog({GIBSON_DATA_DIR "/services"}, HostFiles());
        std::vector<LandApp> apps(2);
        apps[0] = {"Terminal", 1.0f, 0, {"Terminal", 2e8, 0, 2, "org.gnome.Terminal", "claude", {}}, "", 11};
        apps[1] = {"Terminal", 1.0f, 0, {"Terminal", 2e8, 0, 2, "org.gnome.Terminal", "vim", {}}, "", 13};
        const std::vector<OpenWindow> windows{{11, "session", "org.gnome.Terminal", true, false}, {13, "notes", "org.gnome.Terminal", false, false}};
        LandGeometry out;
        BuildApps(District{}, apps, windows, true, out, {}, &catalog);
        // Claude's terminal wears the model; the other keeps its command's icon.
        ASSERT_EQ(out.models.size(), 1u);
        EXPECT_EQ(out.models[0].mesh, ServiceModel(catalog.ForProcess("claude")->model));
        ASSERT_EQ(out.icons.size(), 1u);
        EXPECT_EQ(out.icons[0].appId, "vim");
        // Clicking the model still focuses the terminal.
        EXPECT_GT(out.boxes[0].max.y, apps[0].height + 0.06f + 0.03f);
        EXPECT_EQ(out.boxes[0].pick.windowId, 11u);
        // Without a catalog, the icon as before.
        LandGeometry plain;
        BuildApps(District{}, apps, windows, true, plain);
        EXPECT_TRUE(plain.models.empty());
        EXPECT_EQ(plain.icons.size(), 2u);
    }

    // Places every figure it is asked about a step to the right of its home, walking.
    struct StepAside
    {
        std::vector<std::string> asked;
        FigurePlacer Placer()
        {
            return [this](const std::string& id, float x, float y, float z, bool mobile, const FigureBounds&) {
                asked.push_back(id);
                return mobile ? FigurePose{x + 1, 0, z, 0.5f, true} : FigurePose{x, y, z, 0, false};
            };
        }
    };

    TEST(LocalPorts, ClaudeCodesModelWalksOffItsPlateWithItsCard)
    {
        const ServiceCatalog catalog = LoadServiceCatalog({GIBSON_DATA_DIR "/services"}, HostFiles());
        ASSERT_TRUE(catalog.ForProcess("claude")->roams);
        EXPECT_FALSE(catalog.ForPort(53)->roams);
        StepAside walker;
        LandGeometry home;
        BuildSockets(District{}, {"42375", "53"}, {}, true, home, &catalog, {{"42375", {"claude", {}}}});
        LandGeometry out;
        BuildSockets(District{}, {"42375", "53"}, {}, true, out, &catalog, {{"42375", {"claude", {}}}}, {walker.Placer(), 0, {}});
        // Only the model that roams is walked; the globe stays on its plate.
        ASSERT_EQ(walker.asked.size(), 1u);
        const std::shared_ptr<const ModelMesh> claude = ServiceModel(catalog.ForId("claude")->model);
        const auto first = [](const LandGeometry& g, const std::shared_ptr<const ModelMesh>& mesh) {
            return std::find_if(g.models.begin(), g.models.end(), [&](const ModelDrawBatch& b) { return b.mesh == mesh; })->instances.at(0);
        };
        const ModelInstance at = first(home, claude);
        const ModelInstance walked = first(out, claude);
        EXPECT_FLOAT_EQ(walked.position[0], at.position[0] + 1);
        EXPECT_FLOAT_EQ(walked.yaw, 0.5f);
        // It takes its card along: a box of its own, as the port's.
        ASSERT_EQ(out.boxes.size(), home.boxes.size() + 1);
        const auto own = std::find_if(out.boxes.begin(), out.boxes.end(), [&](const LandBox& b) { return b.min.x > at.position[0] + 0.5f; });
        ASSERT_NE(own, out.boxes.end());
        EXPECT_NE(own->pick.title.find("Claude Code"), std::string::npos);
        // The plate's own box no longer reaches up through where it stood.
        EXPECT_LT(out.boxes[0].max.y, home.boxes[0].max.y);
    }

    TEST(BuildApps, ClaudeCodesModelWalksOffItsTerminalAndStillFocusesIt)
    {
        const ServiceCatalog catalog = LoadServiceCatalog({GIBSON_DATA_DIR "/services"}, HostFiles());
        std::vector<LandApp> apps(1);
        apps[0] = {"Terminal", 1.0f, 0, {"Terminal", 2e8, 0, 2, "org.gnome.Terminal", "claude", {}}, "Terminal", 11};
        const std::vector<OpenWindow> windows{{11, "session", "org.gnome.Terminal", true, false}};
        LandGeometry home;
        BuildApps(District{}, apps, windows, true, home, {}, &catalog);
        StepAside walker;
        LandGeometry out;
        BuildApps(District{}, apps, windows, true, out, {}, &catalog, {walker.Placer(), 0, {}});
        ASSERT_EQ(walker.asked.size(), 1u);
        EXPECT_FLOAT_EQ(out.models[0].instances[0].position[0], home.models[0].instances[0].position[0] + 1);
        // On the floor, and clicking it there still focuses the terminal's window.
        // (the walker put it at height 0, and at time 0 the walking bob is nothing).
        EXPECT_FLOAT_EQ(out.models[0].instances[0].position[1], 0);
        ASSERT_EQ(out.boxes.size(), 2u);
        EXPECT_EQ(out.boxes[1].pick.windowId, 11u);
        EXPECT_LT(out.boxes[0].max.y, home.boxes[0].max.y);
        // Its live picture stays put over the roof.
        ASSERT_EQ(out.screens.size(), 1u);
        EXPECT_FLOAT_EQ(out.screens[0].y, home.screens[0].y);
    }

    TEST(CpuPrism, ThisComputersModelStandsOnTheApexInsideTheCpuBox)
    {
        const std::shared_ptr<const ModelMesh> model = ServiceModel(GIBSON_DATA_DIR "/icons/services/claude.glb");
        ASSERT_TRUE(model);
        SystemSnapshot snapshot;
        snapshot.cores = {0.2f};
        const auto cpuBox = [](const LandGeometry& g) {
            return *std::find_if(g.boxes.begin(), g.boxes.end(), [](const LandBox& b) { return b.pick.title == "CPU" && b.min.y == 0 && b.max.y > 1; });
        };
        LandGeometry plain;
        BuildObelisk(District{}, {{0.2f}, 0.2f}, snapshot, true, plain);
        EXPECT_TRUE(plain.models.empty());
        LandGeometry crowned;
        BuildObelisk(District{}, {{0.2f}, 0.2f}, snapshot, true, crowned, model);
        ASSERT_EQ(crowned.models.size(), 1u);
        const ModelInstance on = crowned.models[0].instances[0];
        const float apex = cpuBox(plain).max.y;
        // On the apex, over the prism's middle, facing the front.
        EXPECT_FLOAT_EQ(on.position[1], apex);
        EXPECT_FLOAT_EQ(on.position[0], cpuBox(plain).pick.anchor.x);
        EXPECT_FLOAT_EQ(on.yaw, 0);
        // No taller or wider than the prism allows.
        EXPECT_LE(on.scale * model->size.y, PrismModelHeight * LocalScale().size + 1e-4f);
        EXPECT_LE(on.scale * std::max(model->size.x, model->size.z), PrismModelWidth * LocalScale().size + 1e-4f);
        // Hovering it is hovering the CPU.
        EXPECT_FLOAT_EQ(cpuBox(crowned).max.y, apex + on.scale * model->size.y);
    }

    TEST(CpuPrism, AnIslandWearsTheModelItsComputerChose)
    {
        const std::shared_ptr<const ModelMesh> model = ServiceModel(GIBSON_DATA_DIR "/icons/services/claude.glb");
        ASSERT_TRUE(model);
        PeerView peer;
        peer.fingerprint = "b";
        peer.name = "Bob";
        peer.state = PeerState::Online;
        peer.paired = true;
        LandGeometry lit;
        BuildIsland(peer, 0, 0, true, "gibson://b", "", SignalsFor(true), true, nullptr, lit, {}, model);
        ASSERT_EQ(lit.models.size(), 1u);
        EXPECT_FLOAT_EQ(lit.models[0].instances[0].tint[0], 1);
        const auto cpu = std::find_if(lit.boxes.begin(), lit.boxes.end(), [](const LandBox& b) { return b.pick.title == "Bob · CPU"; });
        ASSERT_NE(cpu, lit.boxes.end());
        EXPECT_GT(cpu->max.y, lit.models[0].instances[0].position[1]);
        // Asleep, it greys with the prism.
        LandGeometry dark;
        BuildIsland(peer, 0, 0, false, "gibson://b", "", SignalsFor(true), true, nullptr, dark, {}, model);
        ASSERT_EQ(dark.models.size(), 1u);
        EXPECT_LT(dark.models[0].instances[0].tint[0], 1);
    }

    TEST(LocalPorts, ComfyUiOnlyWhenTheProgramIsComfyUi)
    {
        const ServiceCatalog catalog = LoadServiceCatalog({GIBSON_DATA_DIR "/services"}, HostFiles());
        const ServiceSpec* spec = catalog.ForPort(8188);
        ASSERT_NE(spec, nullptr);
        EXPECT_EQ(spec->label, "ComfyUI");
        EXPECT_NE(spec->icon.find("comfyui-light.svg"), std::string::npos);
        EXPECT_TRUE(g_file_test(spec->icon.c_str(), G_FILE_TEST_IS_REGULAR));

        LandGeometry running;
        BuildSockets(District{}, {"8188"}, {}, true, running, &catalog, {{"8188", {"python3", {}, "/home/x/ComfyUI python main.py"}}});
        ASSERT_EQ(running.icons.size(), 1u);
        EXPECT_EQ(running.icons[0].appId, ServiceIconId(*spec));
        EXPECT_NE(running.boxes[0].pick.title.find("ComfyUI"), std::string::npos);

        LandGeometry other;
        BuildSockets(District{}, {"8188"}, {}, true, other, &catalog, {{"8188", {"python3", {}, "python main.py"}}});
        ASSERT_EQ(other.icons.size(), 1u);
        EXPECT_EQ(other.icons[0].appId, "python3");
        EXPECT_EQ(other.boxes[0].pick.title.find("ComfyUI"), std::string::npos);
    }

    TEST(PeerPorts, APeerShowsComfyUiWhenItIsRunningOrInstalled)
    {
        const ServiceCatalog catalog = LoadServiceCatalog({GIBSON_DATA_DIR "/services"}, HostFiles());
        const ServiceSpec* spec = catalog.ForId("comfyui");
        ASSERT_NE(spec, nullptr);
        PeerView peer = Peer("a", "Bob", PeerState::Online, true);
        peer.stats.known = true;
        peer.stats.ports = {{8188, PortListening}};
        peer.portNames = {{8188, "comfyui", "python3"}};
        const auto titled = [](const LandGeometry& out, const std::string& text) {
            return std::find_if(out.boxes.begin(), out.boxes.end(), [&](const LandBox& box) { return box.pick.title.find(text) != std::string::npos; });
        };
        LandGeometry running;
        BuildIsland(peer, 0, 0, true, "t", "d", SignalsFor(true), true, &catalog, running);
        ASSERT_EQ(running.icons.size(), 1u);
        EXPECT_EQ(running.icons[0].appId, ServiceIconId(*spec));
        EXPECT_FLOAT_EQ(running.icons[0].alpha, 1.0f);
        EXPECT_NE(titled(running, "ComfyUI"), running.boxes.end());

        peer.portNames = {{8188, "", "python3"}};
        LandGeometry stranger;
        BuildIsland(peer, 0, 0, true, "t", "d", SignalsFor(true), true, &catalog, stranger);
        for (const LandIcon& icon : stranger.icons)
        {
            EXPECT_NE(icon.appId, ServiceIconId(*spec));
        }
        EXPECT_NE(titled(stranger, "8188"), stranger.boxes.end());
        EXPECT_EQ(titled(stranger, "ComfyUI"), stranger.boxes.end());

        peer.stats.ports = {{8188, PortInstalled}};
        peer.portNames.clear();
        LandGeometry installed;
        BuildIsland(peer, 0, 0, true, "t", "d", SignalsFor(true), true, &catalog, installed);
        ASSERT_EQ(installed.icons.size(), 1u);
        EXPECT_EQ(installed.icons[0].appId, ServiceIconId(*spec));
        EXPECT_LT(installed.icons[0].alpha, 1.0f);
    }

    TEST(LocalPorts, PassimIsDns)
    {
        const ServiceCatalog catalog = LoadServiceCatalog({GIBSON_DATA_DIR "/services"}, HostFiles());
        LandGeometry out;
        // passim's files cannot be read: only its user is known.
        BuildSockets(District{}, {"27500"}, {}, true, out, &catalog, {{"27500", {{}, "passim"}}});
        ASSERT_EQ(out.boxes.size(), 1u);
        EXPECT_NE(out.boxes[0].pick.title.find("DNS"), std::string::npos);
        // It stands its service's model.
        size_t models = 0;
        for (const ModelDrawBatch& batch : out.models)
        {
            models += batch.instances.size();
        }
        EXPECT_EQ(models, 1u);
    }

    TEST(Island, APortTakenAtRandomShowsWhatItIs)
    {
        const ServiceCatalog catalog = LoadServiceCatalog({GIBSON_DATA_DIR "/services"}, HostFiles());
        PeerView peer;
        peer.fingerprint = "b";
        peer.name = "Bob";
        peer.state = PeerState::Online;
        peer.paired = true;
        peer.stats.known = true;
        peer.stats.ports = {{41389, PortListening}, {48577, PortListening}, {50000, PortListening}};
        peer.portNames = {{41389, "", "claude"}, {48577, "hermes", "hermes"}};
        LandGeometry out;
        BuildIsland(peer, 0, 0, true, "", "", SignalsFor(true), true, &catalog, out);
        const auto box = [&](const std::string& title) {
            return std::find_if(out.boxes.begin(), out.boxes.end(), [&](const LandBox& b) { return b.pick.title.starts_with(title); });
        };
        ASSERT_NE(box("Bob · Port 48577"), out.boxes.end());
        EXPECT_EQ(box("Bob · Port 48577")->pick.title, "Bob · Port 48577 · Hermes");
        EXPECT_NE(box("Bob · Port 41389")->pick.detail.find("Opened by claude"), std::string::npos);
        EXPECT_EQ(box("Bob · Port 50000")->pick.detail.find("Opened by"), std::string::npos);
        // Hermes's mark, Claude Code's model (known by the process it told,
        // though it named no service); nothing over the port nobody named.
        std::vector<std::string> icons;
        for (const LandIcon& icon : out.icons)
        {
            icons.push_back(icon.appId);
        }
        EXPECT_EQ(std::count(icons.begin(), icons.end(), ServiceIconId(*catalog.ForId("hermes"))), 1);
        EXPECT_EQ(std::count(icons.begin(), icons.end(), "claude"), 0);
        EXPECT_EQ(box("Bob · Port 41389")->pick.title, "Bob · Port 41389 · Claude Code");
        const std::shared_ptr<const ModelMesh> claude = ServiceModel(catalog.ForId("claude")->model);
        EXPECT_TRUE(std::any_of(out.models.begin(), out.models.end(), [&](const ModelDrawBatch& batch) { return batch.mesh == claude; }));
    }

    TEST(LocalPorts, TheShippedLlamaLoadsWhole)
    {
        const std::shared_ptr<const ModelMesh> llama = ServiceModel(GIBSON_DATA_DIR "/icons/services/ollama.glb");
        ASSERT_TRUE(llama);
        EXPECT_TRUE(llama->colored);
        // Within the import limit, which would simplify it otherwise.
        EXPECT_LE(llama->indices.size() / 3, MaxModelTriangles);
        // Taller than wide, standing on the floor.
        EXPECT_GT(llama->size.y, llama->size.x);
    }

    TEST(ShowScreen, ALitIslandWithShowGrowsAScreen)
    {
        PeerView peer = Peer("b", "Bob", PeerState::Online, true);
        peer.show = true;
        const std::string uri = std::string(ShowScheme) + peer.fingerprint;
        auto screen = [](const LandGeometry& out, const std::string& want) {
            return std::find_if(out.boxes.begin(), out.boxes.end(), [&](const LandBox& box) { return box.pick.uri == want; });
        };
        LandGeometry shown;
        BuildIsland(peer, 0, 0, true, "gibson://b", "", SignalsFor(true), true, nullptr, shown);
        const auto box = screen(shown, uri);
        ASSERT_NE(box, shown.boxes.end());
        EXPECT_EQ(box->pick.title, "Bob");
        EXPECT_GT(box->min.x, 0);
        EXPECT_FLOAT_EQ(box->min.y, IslandScale().padHeight);
        EXPECT_NE(box->pick.detail.find("Double-click to watch it here"), std::string::npos);
        EXPECT_NE(box->pick.detail.find("Right-click to open a file, or for the controls"), std::string::npos);
        EXPECT_TRUE(shown.icons.empty());

        LandGeometry pictured;
        BuildIsland(peer, 0, 0, true, "gibson://b", "", SignalsFor(true), true, nullptr, pictured, {}, nullptr, true, {}, "/tmp/poster.png");
        const auto still = std::find_if(pictured.icons.begin(), pictured.icons.end(), [](const LandIcon& icon) { return icon.file == "/tmp/poster.png"; });
        ASSERT_NE(still, pictured.icons.end());
        EXPECT_TRUE(still->flat);
        EXPECT_GT(still->fitWidth, 0);
        EXPECT_GT(still->fitHeight, 0);
        EXPECT_GT(still->z, box->max.z);

        LandGeometry dark;
        BuildIsland(peer, 0, 0, false, "", "", SignalsFor(true), true, nullptr, dark);
        EXPECT_EQ(screen(dark, uri), dark.boxes.end());

        peer.show = false;
        LandGeometry plain;
        BuildIsland(peer, 0, 0, true, "gibson://b", "", SignalsFor(true), true, nullptr, plain);
        EXPECT_EQ(screen(plain, uri), plain.boxes.end());

        peer.show = true;
        ShowDrag dragging;
        dragging.over = true;
        dragging.welcome = true;
        dragging.hint = "Show 2 files";
        LandGeometry glowing;
        BuildIsland(peer, 0, 0, true, "gibson://b", "", SignalsFor(true), true, nullptr, glowing, {}, nullptr, true, dragging);
        const auto glowingBox = screen(glowing, uri);
        ASSERT_NE(glowingBox, glowing.boxes.end());
        EXPECT_EQ(glowingBox->pick.detail, "Show 2 files");
        EXPECT_TRUE(std::any_of(glowing.labels.begin(), glowing.labels.end(), [](const LandLabel& label) { return label.text == "Show 2 files"; }));
    }
}
