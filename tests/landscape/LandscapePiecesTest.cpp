#include "LandAtlas.h"
#include "RedrawTracker.h"
#include "parts/BuiltinParts.h"
#include "parts/PeerSlots.h"

#include <gtest/gtest.h>

namespace Gibson
{
    namespace
    {
        PeerView Peer(const std::string& fingerprint, const std::string& name, bool paired, bool self = false)
        {
            PeerView peer;
            peer.fingerprint = fingerprint;
            peer.name = name;
            peer.paired = paired;
            peer.self = self;
            return peer;
        }

        LandGeometry OneBlock(float height)
        {
            LandGeometry geometry;
            geometry.blocks.push_back(Block(0, 0, 0, 1, height, 1, {1, 1, 1}));
            return geometry;
        }

        LandLabel Label(const std::string& text)
        {
            return {text, 0, 0, 1, {1, 1, 1}, 1};
        }
    }

    TEST(RedrawTracker, NothingChangedMeansNoRedraw)
    {
        RedrawTracker tracker;
        const LandGeometry geometry = OneBlock(1);
        const SkyColors sky{};
        tracker.Remember(geometry, sky, "a\n");
        EXPECT_FALSE(tracker.Differs(OneBlock(1), sky, "a\n"));
    }

    TEST(RedrawTracker, ABlockThatChangedRedraws)
    {
        RedrawTracker tracker;
        const SkyColors sky{};
        tracker.Remember(OneBlock(1), sky, "");
        EXPECT_TRUE(tracker.Differs(OneBlock(2), sky, ""));
    }

    TEST(RedrawTracker, ALabelOrTheSkyThatChangedRedraws)
    {
        RedrawTracker tracker;
        SkyColors sky{};
        tracker.Remember(OneBlock(1), sky, "a\n");
        EXPECT_TRUE(tracker.Differs(OneBlock(1), sky, "b\n"));
        SkyColors other = sky;
        other.zenith.y += 0.5f;
        EXPECT_TRUE(tracker.Differs(OneBlock(1), other, "a\n"));
    }

    TEST(LandAtlas, LabelsAreRequestedInOrderAndKeyed)
    {
        LandGeometry geometry;
        geometry.labels = {Label("One"), Label("Two")};
        const std::vector<TextRequest> requests = LandAtlas::LabelRequests(geometry);
        ASSERT_EQ(requests.size(), 2u);
        EXPECT_EQ(requests[1].text, "Two");
        EXPECT_EQ(LandAtlas::LabelsKey(geometry), "One\nTwo\n");
    }

    TEST(LandAtlas, EachAppIconIsAskedForOnce)
    {
        LandGeometry geometry;
        geometry.icons = {{"a.desktop", 0, 0, 0, 1}, {"b.desktop", 0, 0, 0, 1}, {"a.desktop", 1, 0, 0, 1}};
        EXPECT_EQ(LandAtlas::AppIcons(geometry), (std::vector<std::string>{"a.desktop", "b.desktop"}));
        EXPECT_EQ(LandAtlas::IconsKey(geometry), "a.desktop\n\nb.desktop\n\n");
    }

    TEST(LandAtlas, AnIconFileIsPartOfTheKey)
    {
        LandGeometry geometry;
        geometry.icons = {{"cursor", 0, 0, 0, 1, "/tmp/cursor.png", {}}};
        EXPECT_EQ(LandAtlas::IconsKey(geometry), "cursor\n/tmp/cursor.png\n");
    }

    TEST(PeerSlots, ThisComputerHasNoPlace)
    {
        PeerSlots slots;
        slots.Set({Peer("me", "Me", true, true), Peer("b", "Bob", true)});
        EXPECT_EQ(slots.Slots().front(), "b");
        EXPECT_EQ(slots.At(0)->name, "Bob");
        for (size_t slot = 0; slot < slots.Slots().size(); ++slot)
        {
            if (slots.At(slot))
            {
                EXPECT_FALSE(slots.At(slot)->self);
            }
        }
    }

    TEST(PeerSlots, AFreePlaceOrOneBeyondTheEndHasNoComputer)
    {
        PeerSlots slots;
        slots.Set({Peer("b", "Bob", true)});
        EXPECT_EQ(slots.At(PeerSlots::MaxDoors + 3), nullptr);
        EXPECT_EQ(PeerSlots{}.At(0), nullptr);
    }

    TEST(PeerSlots, APlaceIsKeptWhileTheComputerIsThere)
    {
        PeerSlots slots;
        slots.Set({Peer("c", "Cy", false)});
        const std::string first = slots.Slots().front();
        slots.Set({Peer("a", "Al", true), Peer("c", "Cy", false)});
        EXPECT_EQ(slots.Slots().front(), first);
    }

    TEST(BuiltinParts, ReturnsTheOnesTheLandscapeTalksTo)
    {
        const BuiltinParts built = MakeBuiltinParts();
        EXPECT_NE(built.sky, nullptr);
        EXPECT_NE(built.symlinks, nullptr);
        EXPECT_NE(built.apps, nullptr);
        EXPECT_NE(built.peers, nullptr);
        // The sky first, the peers before the circuits that end at them.
        ASSERT_GE(built.parts.size(), 4u);
        EXPECT_EQ(built.parts.front().get(), built.sky);
        const auto at = [&](const LandPart* part) {
            for (size_t i = 0; i < built.parts.size(); ++i)
            {
                if (built.parts[i].get() == part)
                {
                    return i;
                }
            }
            return built.parts.size();
        };
        EXPECT_LT(at(built.peers), built.parts.size());
        EXPECT_LT(at(built.peers), at(built.apps));
    }
}
