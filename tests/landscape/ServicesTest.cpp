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

    TEST(ServiceHatIcon, KnowsTheUnitNames)
    {
        // The names come from the unit files: bluetooth.service, not the bluetoothd process.
        for (const char* name : {"bluetooth", "bluetooth.service", "ollama", "ollama.service", "keyd", "crond", "crond.service"})
        {
            EXPECT_FALSE(ServiceHatIcon(name).empty()) << name;
        }
        EXPECT_TRUE(ServiceHatIcon("crond").ends_with("/cron.svg"));
        EXPECT_TRUE(ServiceHatIcon("docker.service").ends_with("/docker.svg"));
        EXPECT_TRUE(ServiceHatIcon("no-such-service").empty());
    }

    TEST(ServiceHatIcon, VendorNamesWearTheirMark)
    {
        for (const char* name : {"nvidia-powerd", "nvidia-persistenced.service", "nvidia_uvm"})
        {
            const std::string icon = ServiceHatIcon(name);
            EXPECT_TRUE(icon.ends_with("/nvidia.svg")) << name << " " << icon;
        }
        // Also as a part of a D-Bus name.
        for (const char* name : {"intel-lpmd", "intel_gpu.service", "org.freedesktop.intel_lpmd", "org.freedesktop.intel_lpmd.service"})
        {
            const std::string icon = ServiceHatIcon(name);
            EXPECT_TRUE(icon.ends_with("/intel.svg")) << name << " " << icon;
        }
        // D-Bus, by its own name and its brokers': dbus, dbus-broker, dbus-daemon.
        for (const char* name : {"dbus", "dbus.service", "dbus-broker", "dbus-broker.service", "dbus-daemon"})
        {
            const std::string icon = ServiceHatIcon(name);
            EXPECT_TRUE(icon.ends_with("/dbus.svg")) << name << " " << icon;
        }
        EXPECT_TRUE(ServiceHatIcon("dbusd").empty());
        for (const char* name : {"flatpak", "flatpak-system-helper.service", "flatpak-add-fedora-repos"})
        {
            const std::string icon = ServiceHatIcon(name);
            EXPECT_TRUE(icon.ends_with("/flatpak.svg")) << name << " " << icon;
        }
        // keyd's helpers wear keyd's keyboard.
        EXPECT_TRUE(ServiceHatIcon("keyd-application-mapper").ends_with("/keyboard.svg"));
        for (const char* name : {"systemd-journald.service", "systemd-logind", "systemd-fsck@dev-disk.service"})
        {
            const std::string icon = ServiceHatIcon(name);
            EXPECT_TRUE(icon.ends_with("/systemd.svg")) << name << " " << icon;
        }
        // Only systemd's own units: not one that merely has the word, nor "systemd" alone.
        EXPECT_TRUE(ServiceHatIcon("grub2-systemd-integration").empty());
        EXPECT_TRUE(ServiceHatIcon("org.freedesktop.systemd1").empty());
        EXPECT_TRUE(ServiceHatIcon("systemd").empty());
        EXPECT_TRUE(ServiceHatIcon("nvidia").empty());
        EXPECT_TRUE(ServiceHatIcon("intel").empty());
        EXPECT_TRUE(ServiceHatIcon("nvidiapowerd").empty());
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

    TEST(FenceOutline, FollowsThePadsRoundedCorners)
    {
        constexpr float Width = 9, Depth = 4.2f, Margin = 0.3f;
        const std::vector<Vec3> outline = FenceOutline(Width, Depth, Margin);
        ASSERT_GT(outline.size(), 20u);
        float minX = 1e9f, maxX = -1e9f, minZ = 1e9f, maxZ = -1e9f;
        float area = 0;
        for (size_t i = 0; i < outline.size(); ++i)
        {
            const Vec3 a = outline[i], b = outline[(i + 1) % outline.size()];
            minX = std::min(minX, a.x);
            maxX = std::max(maxX, a.x);
            minZ = std::min(minZ, a.z);
            maxZ = std::max(maxZ, a.z);
            area += a.x * b.z - b.x * a.z;
        }
        // Its straight sides run the margin out from the pad's.
        EXPECT_NEAR(maxX, Width / 2 + Margin, 1e-4f);
        EXPECT_NEAR(minX, -Width / 2 - Margin, 1e-4f);
        EXPECT_NEAR(maxZ, Depth / 2 + Margin, 1e-4f);
        EXPECT_NEAR(minZ, -Depth / 2 - Margin, 1e-4f);
        // Counter-clockwise from above (x right, z toward the camera).
        EXPECT_GT(area, 0);
        // Its corners round off as the pad's do: nothing out in the square corner,
        // and every point at least the margin out from the pad's own outline.
        const std::vector<Vec3> pad = FenceOutline(Width, Depth, 0);
        for (const Vec3& p : outline)
        {
            // Well clear of where a square corner would be.
            for (const float sx : {-1.0f, 1.0f})
            {
                for (const float sz : {-1.0f, 1.0f})
                {
                    EXPECT_GT(Length(p - Vec3{sx * (Width / 2 + Margin), 0, sz * (Depth / 2 + Margin)}), 0.3f) << p.x << ", " << p.z;
                }
            }
            float nearest = 1e9f;
            for (const Vec3& q : pad)
            {
                nearest = std::min(nearest, Length(p - q));
            }
            EXPECT_GT(nearest, Margin * 0.6f);
        }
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
        // One mesh of lines, in the island's border color.
        ASSERT_EQ(out.models.size(), 1u);
        ASSERT_EQ(out.models[0].instances.size(), 1u);
        const ModelInstance& fence = out.models[0].instances[0];
        ExpectTint(&fence, SignalsFor(context.dark).trace);
        EXPECT_GT(fence.glow, 0.0f);
        EXPECT_TRUE(out.blocks.empty());
        const Vec3 center = LocalStationCenter(context.district);
        const float front = StationFrontEdge(center, LocalScale().padDepth);
        const float back = center.z - LocalScale().padDepth / 2;
        float minX = 1e9f, maxX = -1e9f, minZ = 1e9f, maxZ = -1e9f;
        for (const ModelVertex& vertex : out.models[0].mesh->vertices)
        {
            minX = std::min(minX, fence.position[0] + vertex.position[0]);
            maxX = std::max(maxX, fence.position[0] + vertex.position[0]);
            minZ = std::min(minZ, fence.position[2] + vertex.position[2]);
            maxZ = std::max(maxZ, fence.position[2] + vertex.position[2]);
        }
        // All the way around, just outside the pad.
        EXPECT_LT(minX, center.x - context.district.padLeft);
        EXPECT_GT(maxX, center.x + context.district.padRight);
        EXPECT_LT(minZ, back);
        EXPECT_GT(maxZ, front);
        EXPECT_LT(maxZ, front + 0.5f);
        // And in front of the first row of services.
        LandGeometry robots;
        BuildServices(context.district, {{"cron", "", "active", "running", "enabled"}}, true, 0, robots);
        EXPECT_LT(maxZ, MeshAt(robots, ServiceFigure().helmet, 0)->position[2]);
        // Each side tells what it is.
        EXPECT_EQ(std::count_if(out.boxes.begin(), out.boxes.end(), [](const LandBox& box) { return box.pick.title == "firewalld"; }), 4);

        // Disabled: gray, and no light of its own; the same mesh.
        snapshot.services[0] = {"firewalld", "", "inactive", "dead", "disabled"};
        part.Update(snapshot, context);
        LandGeometry off;
        part.Build(context, off);
        ASSERT_EQ(off.models.size(), 1u);
        EXPECT_EQ(off.models[0].mesh, out.models[0].mesh);
        EXPECT_FLOAT_EQ(off.models[0].instances[0].glow, 0.0f);
        ExpectTint(&off.models[0].instances[0], FenceColor(snapshot.services[0], context.dark));

        // A wider pad: a fence of its own size.
        context.district.padRight += 2;
        LandGeometry wider;
        part.Build(context, wider);
        EXPECT_NE(wider.models[0].mesh, out.models[0].mesh);
        EXPECT_GT(wider.models[0].mesh->size.x, out.models[0].mesh->size.x + 1.9f);

        // Gone: no fence.
        snapshot.services = {{"cron", "", "active", "running", "enabled"}};
        part.Update(snapshot, context);
        LandGeometry none;
        part.Build(context, none);
        EXPECT_EQ(std::count_if(none.models.begin(), none.models.end(), [&](const ModelDrawBatch& b) { return b.mesh == out.models[0].mesh; }), 0);
    }
}
