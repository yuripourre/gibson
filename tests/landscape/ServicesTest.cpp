#include "ServiceFigure.h"
#include "ServiceYard.h"
#include "Station.h"
#include "parts/ServicesPart.h"

#include <gtest/gtest.h>

#include <algorithm>

namespace Gibson
{
    namespace
    {
        const ModelInstance* MeshAt(const LandGeometry& out, const std::shared_ptr<const ModelMesh>& mesh, size_t index)
        {
            const auto batch = std::find_if(out.models.begin(), out.models.end(), [&](const ModelDrawBatch& item) { return item.mesh == mesh; });
            if (batch == out.models.end() || index >= batch->instances.size())
            {
                return nullptr;
            }
            return &batch->instances[index];
        }

        const LandLabel* LabelOf(const LandGeometry& out, const std::string& text)
        {
            const auto found = std::find_if(out.labels.begin(), out.labels.end(), [&](const LandLabel& label) { return label.text == text; });
            return found == out.labels.end() ? nullptr : &*found;
        }

        void ExpectTint(const ModelInstance* instance, Vec3 tint)
        {
            ASSERT_NE(instance, nullptr);
            EXPECT_FLOAT_EQ(instance->tint[0], tint.x);
            EXPECT_FLOAT_EQ(instance->tint[1], tint.y);
            EXPECT_FLOAT_EQ(instance->tint[2], tint.z);
        }

        bool HasText(const LandGeometry& out, const std::string& text)
        {
            return std::any_of(out.labels.begin(), out.labels.end(), [&](const LandLabel& label) { return label.text == text; });
        }
    }

    TEST(ServiceBodyColor, StaysWithTheName)
    {
        const Vec3 docker = ServiceBodyColor("docker");
        EXPECT_FLOAT_EQ(ServiceBodyColor("docker").x, docker.x);
        EXPECT_FLOAT_EQ(ServiceBodyColor("docker").y, docker.y);
        EXPECT_FLOAT_EQ(ServiceBodyColor("docker").z, docker.z);
        bool differs = false;
        for (const char* name : {"sshd", "cron", "bluetooth", "nginx", "cups", "libvirtd"})
        {
            const Vec3 other = ServiceBodyColor(name);
            differs = differs || other.x != docker.x || other.y != docker.y || other.z != docker.z;
        }
        EXPECT_TRUE(differs);
    }

    TEST(ServiceLampColor, UsesIndicatorColors)
    {
        const std::vector<std::pair<std::string, Vec3>> cases{{"active", LampGreen}, {"activating", LampAmber}, {"deactivating", LampAmber},
            {"reloading", LampAmber}, {"failed", LampRed}, {"inactive", LampOff}, {"", LampOff}};
        for (const auto& [active, color] : cases)
        {
            const Vec3 lamp = ServiceLampColor(active);
            EXPECT_FLOAT_EQ(lamp.x, color.x) << active;
            EXPECT_FLOAT_EQ(lamp.y, color.y) << active;
            EXPECT_FLOAT_EQ(lamp.z, color.z) << active;
        }
    }

    TEST(ServiceFigure, StandsOnTheFloorWithNothingUnderIt)
    {
        for (const auto& mesh : {ServiceFigure().body, ServiceFigure().bodyGray, ServiceFigure().helmet, ServiceFigure().helmetTrim, ServiceFigure().boots,
                 ServiceFigure().lamp})
        {
            ASSERT_TRUE(mesh);
            EXPECT_FALSE(mesh->indices.empty());
            for (const ModelVertex& vertex : mesh->vertices)
            {
                EXPECT_GE(vertex.position[1], -0.001f);
            }
        }
    }

    TEST(BuildServices, ShowsAStoppedServiceAndAFailedOne)
    {
        const District district{0, -10, 20};
        const std::vector<SystemService> services{
            {"cron", "Regular background program processing daemon", "failed", "failed", "enabled"},
            {"docker", "Docker Application Container Engine", "inactive", "dead", "disabled"},
        };
        LandGeometry out;
        BuildServices(district, services, true, 0, out);
        EXPECT_TRUE(HasText(out, "cron"));
        EXPECT_TRUE(HasText(out, "docker"));
        EXPECT_TRUE(out.blocks.empty());
        const Vec3 failed = ServiceLampColor("failed");
        const Vec3 tint = ServiceBodyColor("cron");
        const ModelInstance* body = MeshAt(out, ServiceFigure().helmet, 0);
        ASSERT_NE(body, nullptr);
        ExpectTint(body, tint);
        EXPECT_GT(body->position[2], StationFrontEdge(LocalStationCenter(district), LocalScale().padDepth));
        const ModelInstance* beside = MeshAt(out, ServiceFigure().helmet, 1);
        ASSERT_NE(beside, nullptr);
        EXPECT_GT(beside->position[0], body->position[0]);
        EXPECT_FLOAT_EQ(beside->position[2], body->position[2]);
        ExpectTint(MeshAt(out, ServiceFigure().boots, 0), tint);
        ExpectTint(MeshAt(out, ServiceFigure().lamp, 0), failed);
        ExpectTint(MeshAt(out, ServiceFigure().body, 0), Vec3{1, 1, 1});
        ExpectTint(MeshAt(out, ServiceFigure().helmet, 1), ServiceGray);
        // Stopped: only its helmet, gray, lying on the floor.
        EXPECT_EQ(MeshAt(out, ServiceFigure().boots, 1), nullptr);
        EXPECT_EQ(MeshAt(out, ServiceFigure().bodyGray, 0), nullptr);
        EXPECT_FLOAT_EQ(MeshAt(out, ServiceFigure().helmet, 1)->position[1], -beside->scale * ServiceHelmetSink());
        ExpectTint(MeshAt(out, ServiceFigure().helmetTrim, 1), ServiceGray);
        // Its lamp is off, not gray.
        ExpectTint(MeshAt(out, ServiceFigure().lamp, 1), LampOff);
        EXPECT_EQ(MeshAt(out, ServiceFigure().body, 1), nullptr);
        // Lit while it shows a status, not while gray.
        // Its own color, not faded toward white by a glow.
        EXPECT_EQ(MeshAt(out, ServiceFigure().lamp, 0)->glow, 0);
        const LandLabel* docker = LabelOf(out, "docker");
        ASSERT_NE(docker, nullptr);
        const Vec3 muted = TextColorsFor(true).muted;
        EXPECT_FLOAT_EQ(docker->color.x, muted.x);
        EXPECT_FLOAT_EQ(docker->color.y, muted.y);
        EXPECT_FLOAT_EQ(docker->color.z, muted.z);
        const auto card = std::find_if(out.boxes.begin(), out.boxes.end(), [](const LandBox& box) { return box.pick.title == "docker"; });
        ASSERT_NE(card, out.boxes.end());
        EXPECT_EQ(card->pick.detail, "docker — inactive (dead), disabled\nDocker Application Container Engine");
    }

    TEST(BuildServices, GraysADisabledRunningRobotAndAnInactiveEnabledOne)
    {
        const std::vector<SystemService> services{
            {"sshd", "", "active", "running", "disabled"},
            {"cups", "", "inactive", "dead", "enabled"},
            {"nginx", "", "active", "running", "enabled"},
        };
        LandGeometry out;
        BuildServices(District{0, -10, 20}, services, true, 0, out);
        ExpectTint(MeshAt(out, ServiceFigure().helmet, 0), ServiceGray);
        // Disabled but running: gray, with its lamp green.
        ExpectTint(MeshAt(out, ServiceFigure().lamp, 0), LampGreen);
        ExpectTint(MeshAt(out, ServiceFigure().helmet, 1), ServiceGray);
        ExpectTint(MeshAt(out, ServiceFigure().lamp, 1), LampOff);
        ExpectTint(MeshAt(out, ServiceFigure().helmet, 2), ServiceBodyColor("nginx"));
        ExpectTint(MeshAt(out, ServiceFigure().lamp, 2), LampGreen);
        ExpectTint(MeshAt(out, ServiceFigure().body, 0), Vec3{1, 1, 1});
        // sshd is disabled but running: standing, gray. cups is stopped: its helmet alone, on the floor.
        ExpectTint(MeshAt(out, ServiceFigure().bodyGray, 0), ServiceGray);
        EXPECT_FLOAT_EQ(MeshAt(out, ServiceFigure().helmet, 0)->position[1], 0);
        EXPECT_EQ(MeshAt(out, ServiceFigure().bodyGray, 1), nullptr);
        EXPECT_LT(MeshAt(out, ServiceFigure().helmet, 1)->position[1], 0);
        EXPECT_EQ(MeshAt(out, ServiceFigure().boots, 2), nullptr);
        EXPECT_FLOAT_EQ(MeshAt(out, ServiceFigure().helmet, 2)->position[1], 0);
    }

    TEST(ServiceFigure, GrayBodyAndWhiteLampCarryNoHue)
    {
        ASSERT_TRUE(ServiceFigure().bodyGray);
        for (const ModelVertex& vertex : ServiceFigure().bodyGray->vertices)
        {
            EXPECT_FLOAT_EQ(vertex.color[0], vertex.color[1]);
            EXPECT_FLOAT_EQ(vertex.color[1], vertex.color[2]);
        }
        for (const ModelVertex& vertex : ServiceFigure().lamp->vertices)
        {
            EXPECT_FLOAT_EQ(vertex.color[0], 1);
            EXPECT_FLOAT_EQ(vertex.color[1], 1);
            EXPECT_FLOAT_EQ(vertex.color[2], 1);
        }
    }

    TEST(BuildServices, FillsARowAcrossBeforeTheNextRowInFront)
    {
        const District district{0, -10, 20};
        std::vector<SystemService> services;
        constexpr int Count = 40;
        for (int i = 0; i < Count; ++i)
        {
            services.push_back({"s" + std::to_string(i), "", "active", "running", "enabled"});
        }
        LandGeometry out;
        BuildServices(district, services, true, 0, out);
        const ModelInstance* first = MeshAt(out, ServiceFigure().body, 0);
        ASSERT_NE(first, nullptr);
        const float front = StationFrontEdge(LocalStationCenter(district), LocalScale().padDepth);
        EXPECT_GT(first->position[2], front);
        size_t row = 1;
        for (; row < static_cast<size_t>(Count); ++row)
        {
            const ModelInstance* next = MeshAt(out, ServiceFigure().body, row);
            ASSERT_NE(next, nullptr);
            if (next->position[2] > first->position[2])
            {
                break;
            }
            EXPECT_FLOAT_EQ(next->position[2], first->position[2]);
            EXPECT_GT(next->position[0], MeshAt(out, ServiceFigure().body, row - 1)->position[0]);
        }
        ASSERT_LT(row, static_cast<size_t>(Count));
        const ModelInstance* below = MeshAt(out, ServiceFigure().body, row);
        ASSERT_NE(below, nullptr);
        EXPECT_FLOAT_EQ(below->position[0], first->position[0]);
        EXPECT_GT(below->position[2], first->position[2]);
    }

    TEST(ServicesPart, CountsTheServicesThatDoNotFit)
    {
        ServicesPart part;
        SystemSnapshot snapshot;
        for (size_t i = 0; i < MaxShownServices + 3; ++i)
        {
            snapshot.services.push_back({"s" + std::to_string(i), "", "inactive", "dead", "static"});
        }
        LandContext context;
        part.Update(snapshot, context);
        LandGeometry out;
        part.Build(context, out);
        EXPECT_TRUE(HasText(out, "+3"));
        EXPECT_EQ(std::count_if(out.boxes.begin(), out.boxes.end(), [](const LandBox& box) { return !box.pick.title.empty(); }), MaxShownServices);
    }

    TEST(FenceColor, CyanWhileRunningGrayWhenDisabled)
    {
        const auto same = [](Vec3 a, Vec3 b) { return a.x == b.x && a.y == b.y && a.z == b.z; };
        EXPECT_TRUE(same(FenceColor({"firewalld", "", "active", "running", "enabled"}, true), SignalsFor(true).trace));
        EXPECT_TRUE(same(FenceColor({"firewalld", "", "active", "running", "enabled"}, false), SignalsFor(false).trace));
        const Vec3 disabled = FenceColor({"firewalld", "", "inactive", "dead", "disabled"}, true);
        EXPECT_FALSE(same(disabled, SignalsFor(true).trace));
        // Gray: no hue.
        EXPECT_NEAR(disabled.x, disabled.z, 0.1f);
        // Disabled while it runs is still gray; stopped too.
        EXPECT_TRUE(same(FenceColor({"firewalld", "", "active", "running", "disabled"}, true), disabled));
        EXPECT_TRUE(same(FenceColor({"firewalld", "", "inactive", "dead", "enabled"}, true), disabled));
        EXPECT_TRUE(same(FenceColor({"firewalld", "", "failed", "failed", "disabled"}, true), LampRed));
        EXPECT_TRUE(same(FenceColor({"firewalld", "", "activating", "start", "enabled"}, true), LampAmber));
    }

    TEST(ServicesPart, TheFirewallIsAFenceAroundThePadNotARobot)
    {
        ServicesPart part;
        SystemSnapshot snapshot;
        snapshot.services = {{"firewalld", "firewall daemon", "active", "running", "enabled"}};
        LandContext context;
        part.Update(snapshot, context);
        LandGeometry out;
        part.Build(context, out);
        EXPECT_EQ(MeshAt(out, ServiceFigure().helmet, 0), nullptr);
        EXPECT_FALSE(HasText(out, "firewalld"));
        ASSERT_GT(out.blocks.size(), 40u);
        const Vec3 center = LocalStationCenter(context.district);
        const float front = StationFrontEdge(center, LocalScale().padDepth);
        const float back = center.z - LocalScale().padDepth / 2;
        float minX = 1e9f, maxX = -1e9f, minZ = 1e9f, maxZ = -1e9f;
        for (const BlockInstance& block : out.blocks)
        {
            // Lines: too thin to throw a shadow, lit in the island's border color.
            EXPECT_LT(std::min(block.scale[0], block.scale[2]), 0.12f);
            EXPECT_FLOAT_EQ(block.color[0], SignalsFor(context.dark).trace.x);
            EXPECT_GT(block.emissive, 0.0f);
            minX = std::min(minX, block.position[0]);
            maxX = std::max(maxX, block.position[0]);
            minZ = std::min(minZ, block.position[2]);
            maxZ = std::max(maxZ, block.position[2]);
        }
        EXPECT_TRUE(LandShadows(out.blocks, out.pads).empty());
        // All the way around, just outside the pad.
        EXPECT_LT(minX, center.x - context.district.padLeft);
        EXPECT_GT(maxX, center.x + context.district.padRight);
        EXPECT_LT(minZ, back);
        EXPECT_GT(maxZ, front);
        // And in front of the first row of services.
        LandGeometry robots;
        BuildServices(context.district, {{"cron", "", "active", "running", "enabled"}}, true, 0, robots);
        EXPECT_LT(maxZ, MeshAt(robots, ServiceFigure().helmet, 0)->position[2]);
        // Each side tells what it is.
        EXPECT_EQ(std::count_if(out.boxes.begin(), out.boxes.end(), [](const LandBox& box) { return box.pick.title == "firewalld"; }), 4);

        // Disabled: gray, and no light of its own.
        snapshot.services[0] = {"firewalld", "", "inactive", "dead", "disabled"};
        part.Update(snapshot, context);
        LandGeometry off;
        part.Build(context, off);
        ASSERT_FALSE(off.blocks.empty());
        EXPECT_FLOAT_EQ(off.blocks[0].emissive, 0.0f);
        EXPECT_FLOAT_EQ(off.blocks[0].color[0], FenceColor(snapshot.services[0], context.dark).x);

        // Gone: no fence.
        snapshot.services = {{"cron", "", "active", "running", "enabled"}};
        part.Update(snapshot, context);
        LandGeometry none;
        part.Build(context, none);
        EXPECT_TRUE(none.blocks.empty());
    }
}
