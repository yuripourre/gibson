#include "LandAtlas.h"
#include "ModelMesh.h"
#include "RedrawTracker.h"
#include "parts/BuiltinParts.h"
#include "parts/CircuitsPart.h"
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

    TEST(RedrawTracker, AModelThatChangedRedraws)
    {
        RedrawTracker tracker;
        LandGeometry geometry = OneBlock(1);
        const SkyColors sky{};
        const auto mesh = std::make_shared<ModelMesh>();
        geometry.models.push_back({mesh, {{{0, 0, 0}, 1, {1, 0, 0}, 0}}});
        tracker.Remember(geometry, sky, "");
        EXPECT_FALSE(tracker.Differs(geometry, sky, ""));
        geometry.models[0].instances[0].tint[1] = 1;
        EXPECT_TRUE(tracker.Differs(geometry, sky, ""));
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
        size_t circuits = built.parts.size();
        for (size_t i = 0; i < built.parts.size(); ++i)
        {
            if (dynamic_cast<const CircuitsPart*>(built.parts[i].get()) != nullptr)
            {
                circuits = i;
                break;
            }
        }
        EXPECT_LT(at(built.apps), circuits);
    }

    TEST(LandShadows, ABlockOnTheFloorThrowsOneAwayFromTheSun)
    {
        const std::vector<ShadowInstance> shadows = LandShadows({Block(2, 0, 3, 1, 2, 0.5f, {1, 1, 1})});
        ASSERT_EQ(shadows.size(), 1u);
        EXPECT_FLOAT_EQ(shadows[0].halfSize[0], 0.5f);
        EXPECT_FLOAT_EQ(shadows[0].halfSize[1], 0.25f);
        // The sun is front-left, so the shadow falls behind and to the right.
        EXPECT_GT(shadows[0].center[0], 2);
        EXPECT_LT(shadows[0].center[1], 3);
    }

    TEST(LandShadows, SkipsWhatWouldNotShow)
    {
        const std::vector<BlockInstance> blocks{
            Block(0, 0.2f, 0, 1, 2, 1, {1, 1, 1}),  // standing on another block
            Block(0, 0, 0, 1, 0.03f, 1, {1, 1, 1}), // a plate on the floor
            Block(0, 0, 0, 0.08f, 1, 0.08f, {1, 1, 1}), // a thin post
        };
        EXPECT_TRUE(LandShadows(blocks).empty());
    }

    TEST(LandShadows, AreSoftButNeverBlurry)
    {
        const std::vector<ShadowInstance> shadows = LandShadows({Block(0, 0, 0, 1, 50, 1, {1, 1, 1})});
        ASSERT_EQ(shadows.size(), 1u);
        EXPECT_LE(shadows[0].blur, 0.8f);
        EXPECT_LE(shadows[0].opacity, 1.0f);
    }

    TEST(LandGlows, OnlyWhatShinesLightsTheFloor)
    {
        const std::vector<GlowInstance> glows =
            LandGlows({Block(0, 0, 0, 1, 1, 1, {1, 1, 1}), Lit(Block(4, 0.5f, 5, 2, 1, 1, {0.5f, 0.25f, 0.125f}), 0.1f), Lit(Block(4, 0.5f, 5, 2, 1, 1, {0.5f, 0.25f, 0.125f}), 1)});
        ASSERT_EQ(glows.size(), 1u);
        EXPECT_FLOAT_EQ(glows[0].center[0], 4);
        EXPECT_FLOAT_EQ(glows[0].center[1], 5);
        EXPECT_FLOAT_EQ(glows[0].color[0], 0.5f);
        EXPECT_GT(glows[0].color[3], 0);
        EXPECT_LT(glows[0].color[3], 0.5f);
    }

    TEST(LandGlows, BrighterBlocksGlowMore)
    {
        const std::vector<GlowInstance> glows = LandGlows({Lit(Block(0, 0, 0, 1, 1, 1, {1, 1, 1}), 0.4f), Lit(Block(0, 0, 0, 1, 1, 1, {1, 1, 1}), 0.8f)});
        ASSERT_EQ(glows.size(), 2u);
        EXPECT_LT(glows[0].color[3], glows[1].color[3]);
    }

    TEST(LandGlows, AWidePadGlowsCloseAroundIt)
    {
        const std::vector<GlowInstance> glows = LandGlows({Lit(Block(0, 0, 0, 20, 0.16f, 6, {0, 1, 1}), 1)});
        ASSERT_EQ(glows.size(), 1u);
        EXPECT_LE(glows[0].blur, 1.5f);
    }

    TEST(LandGlows, TheThemeSetsHowStrongly)
    {
        const std::vector<BlockInstance> blocks{Lit(Block(0, 0, 0, 1, 1, 1, {1, 1, 1}), 1)};
        EXPECT_LT(LandGlows(blocks, {}, 0.1f)[0].color[3], LandGlows(blocks, {}, 0.3f)[0].color[3]);
    }

    TEST(AddPolyline, LegsMeetEdgeToEdgeAtEachTurn)
    {
        LandGeometry out;
        // Along x, then along z, with a repeated point that adds no leg.
        AddPolyline(out, {{0, 0, 0}, {2, 0, 0}, {2, 0, 0}, {2, 0, 3}}, 0.1f, FlowKind::Trace, {1, 1, 1}, 1);
        ASSERT_EQ(out.flows.size(), 2u);
        // The ends of the line stay where they are.
        EXPECT_FLOAT_EQ(out.flows[0].segment[0], 0);
        EXPECT_FLOAT_EQ(out.flows[1].segment[3], 3);
        // The leg in covers the corner; the leg out starts just past it.
        EXPECT_FLOAT_EQ(out.flows[0].segment[2], 2.05f);
        EXPECT_FLOAT_EQ(out.flows[0].segment[3], 0);
        EXPECT_FLOAT_EQ(out.flows[1].segment[0], 2);
        EXPECT_FLOAT_EQ(out.flows[1].segment[1], 0.05f);
    }

    TEST(Lit, StaysInRange)
    {
        EXPECT_FLOAT_EQ(Lit(Block(0, 0, 0, 1, 1, 1, {1, 1, 1}), 2).emissive, 1);
        EXPECT_FLOAT_EQ(Lit(Block(0, 0, 0, 1, 1, 1, {1, 1, 1}), -1).emissive, 0);
        EXPECT_FLOAT_EQ(Block(0, 0, 0, 1, 1, 1, {1, 1, 1}).emissive, 0);
    }
}
