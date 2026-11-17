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
        const ModelInstance* BodyOf(const LandGeometry& out)
        {
            const auto batch = std::find_if(out.models.begin(), out.models.end(), [](const ModelDrawBatch& item) { return item.mesh == ServiceFigure().body; });
            if (batch == out.models.end() || batch->instances.empty())
            {
                return nullptr;
            }
            return &batch->instances.front();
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
        for (const auto& mesh : {ServiceFigure().body, ServiceFigure().face, ServiceFigure().boots, ServiceFigure().cap, ServiceFigure().cross})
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
        ASSERT_EQ(out.blocks.size(), 2u);
        const Vec3 failed = ServiceStatusColor("failed", SignalsFor(true), TextColorsFor(true));
        EXPECT_FLOAT_EQ(out.blocks[0].color[0], failed.x);
        EXPECT_FLOAT_EQ(out.blocks[0].color[1], failed.y);
        EXPECT_FLOAT_EQ(out.blocks[0].color[2], failed.z);
        EXPECT_GT(out.blocks[0].emissive, 0.5f);
        EXPECT_FLOAT_EQ(out.blocks[1].color[0], SignalsFor(true).stone.x);
        EXPECT_FLOAT_EQ(out.blocks[1].emissive, 0);
        EXPECT_LT(out.blocks[0].position[0], district.ox - district.padLeft);
        const ModelInstance* body = BodyOf(out);
        ASSERT_NE(body, nullptr);
        const Vec3 tint = ServiceBodyColor("cron");
        EXPECT_FLOAT_EQ(body->tint[0], tint.x);
        EXPECT_FLOAT_EQ(body->tint[1], tint.y);
        EXPECT_FLOAT_EQ(body->tint[2], tint.z);
        const auto boots = std::find_if(out.models.begin(), out.models.end(), [](const ModelDrawBatch& item) { return item.mesh == ServiceFigure().boots; });
        ASSERT_NE(boots, out.models.end());
        ASSERT_FALSE(boots->instances.empty());
        EXPECT_FLOAT_EQ(boots->instances.front().tint[0], tint.x);
        EXPECT_FLOAT_EQ(boots->instances.front().tint[1], tint.y);
        EXPECT_FLOAT_EQ(boots->instances.front().tint[2], tint.z);
        const auto card = std::find_if(out.boxes.begin(), out.boxes.end(), [](const LandBox& box) { return box.pick.title == "docker"; });
        ASSERT_NE(card, out.boxes.end());
        EXPECT_EQ(card->pick.detail, "docker — inactive (dead), disabled\nDocker Application Container Engine");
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
