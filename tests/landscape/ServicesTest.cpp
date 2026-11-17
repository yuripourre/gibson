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

    TEST(ServiceFigure, StandsOnTheFloorWithNothingUnderIt)
    {
        for (const auto& mesh : {ServiceFigure().body, ServiceFigure().face, ServiceFigure().faceGray, ServiceFigure().boots, ServiceFigure().cap,
                 ServiceFigure().cross})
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
        const Vec3 failed = ServiceStatusColor("failed", SignalsFor(true), TextColorsFor(true));
        const Vec3 tint = ServiceBodyColor("cron");
        const ModelInstance* body = MeshAt(out, ServiceFigure().body, 0);
        ASSERT_NE(body, nullptr);
        ExpectTint(body, tint);
        EXPECT_GT(body->position[2], StationFrontEdge(LocalStationCenter(district), LocalScale().padDepth));
        const ModelInstance* beside = MeshAt(out, ServiceFigure().body, 1);
        ASSERT_NE(beside, nullptr);
        EXPECT_GT(beside->position[0], body->position[0]);
        EXPECT_FLOAT_EQ(beside->position[2], body->position[2]);
        ExpectTint(MeshAt(out, ServiceFigure().boots, 0), tint);
        ExpectTint(MeshAt(out, ServiceFigure().cross, 0), failed);
        ExpectTint(MeshAt(out, ServiceFigure().face, 0), Vec3{1, 1, 1});
        ExpectTint(MeshAt(out, ServiceFigure().cap, 0), Vec3{1, 1, 1});
        ExpectTint(MeshAt(out, ServiceFigure().body, 1), NurseGray);
        ExpectTint(MeshAt(out, ServiceFigure().boots, 1), NurseGray);
        ExpectTint(MeshAt(out, ServiceFigure().cap, 1), NurseGray);
        ExpectTint(MeshAt(out, ServiceFigure().cross, 1), NurseGray);
        ExpectTint(MeshAt(out, ServiceFigure().faceGray, 0), NurseGray);
        EXPECT_EQ(MeshAt(out, ServiceFigure().face, 1), nullptr);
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

    TEST(BuildServices, GraysADisabledRunningNurseAndAnInactiveEnabledOne)
    {
        const std::vector<SystemService> services{
            {"sshd", "", "active", "running", "disabled"},
            {"cups", "", "inactive", "dead", "enabled"},
            {"nginx", "", "active", "running", "enabled"},
        };
        LandGeometry out;
        BuildServices(District{0, -10, 20}, services, true, 0, out);
        ExpectTint(MeshAt(out, ServiceFigure().body, 0), NurseGray);
        ExpectTint(MeshAt(out, ServiceFigure().cross, 0), NurseGray);
        ExpectTint(MeshAt(out, ServiceFigure().body, 1), NurseGray);
        ExpectTint(MeshAt(out, ServiceFigure().cross, 1), NurseGray);
        ExpectTint(MeshAt(out, ServiceFigure().body, 2), ServiceBodyColor("nginx"));
        ExpectTint(MeshAt(out, ServiceFigure().cross, 2), ServiceStatusColor("active", SignalsFor(true), TextColorsFor(true)));
        ExpectTint(MeshAt(out, ServiceFigure().face, 0), Vec3{1, 1, 1});
        EXPECT_EQ(MeshAt(out, ServiceFigure().faceGray, 2), nullptr);
    }

    TEST(ServiceFigure, GrayFaceAndCrossCarryNoHue)
    {
        ASSERT_TRUE(ServiceFigure().faceGray);
        for (const ModelVertex& vertex : ServiceFigure().faceGray->vertices)
        {
            EXPECT_FLOAT_EQ(vertex.color[0], vertex.color[1]);
            EXPECT_FLOAT_EQ(vertex.color[1], vertex.color[2]);
        }
        for (const ModelVertex& vertex : ServiceFigure().cross->vertices)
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
}
