#include "Landscape.h"
#include "parts/PeersPart.h"

#include <gtest/gtest.h>

#include <algorithm>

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
        EXPECT_EQ(part.Slots()[0], "a");
        EXPECT_EQ(part.Slots()[1], "b");
        EXPECT_EQ(part.Slots()[2], "c");
    }

    TEST(PeersPart, OnlyEightDoors)
    {
        PeersPart part;
        std::vector<PeerView> peers;
        for (int i = 0; i < 12; ++i)
        {
            peers.push_back(Peer(std::string(1, static_cast<char>('a' + i)), "P" + std::to_string(i), PeerState::Online, true));
        }
        part.Set(peers);
        LandGeometry out;
        EXPECT_EQ(Boxes(part, out), PeersPart::MaxDoors);
    }

    TEST(PeersPart, AnOffComputerIsGreyWithNoGaugesAndSaysSo)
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

        EXPECT_LT(offOut.blocks.size(), onOut.blocks.size());
        const auto turnedOff = std::find_if(offOut.labels.begin(), offOut.labels.end(), [](const LandLabel& l) { return l.text == "(turned off)"; });
        EXPECT_NE(turnedOff, offOut.labels.end());
        EXPECT_NE(offOut.boxes[0].pick.detail.find("(turned off)"), std::string::npos);
        EXPECT_TRUE(offOut.boxes[0].pick.uri.empty());
        EXPECT_FALSE(onOut.boxes[0].pick.uri.empty());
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
}
