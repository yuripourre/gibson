#include "WebPart.h"

#include "Station.h"

#include <cmath>
#include <memory>

namespace Gibson
{
    namespace
    {
        // The front right corner of the pad, past the ports: the tanks and the ports
        // stand behind it, so it is seen from the front.
        constexpr float WellX = 4.1f;
        constexpr float WellZ = 1.75f;

        // A tech well, one mesh: a short tube with a closed bottom, stone outside and a
        // bright cyan inside, so the shaft glows.
        constexpr float OuterRadius = 0.45f;
        constexpr float InnerRadius = 0.31f;
        constexpr float Height = 0.28f;
        // The floor of the shaft, above the pad, so the shaft has depth.
        constexpr float FloorHeight = 0.05f;
        constexpr int Segments = 32;
        // A touch of white, so the cyan reads as light and not as paint.
        constexpr float Glow = 0.12f;
        constexpr float PickMargin = 0.05f;

        constexpr float Pi = 3.14159265f;

        // A flat-shaded quad, wound to face `normal`.
        void Quad(ModelMesh& mesh, Vec3 a, Vec3 b, Vec3 c, Vec3 d, Vec3 normal, Vec3 color)
        {
            const auto first = static_cast<uint32_t>(mesh.vertices.size());
            for (const Vec3& p : {a, b, c, d})
            {
                mesh.vertices.push_back({{p.x, p.y, p.z}, {normal.x, normal.y, normal.z}, {color.x, color.y, color.z}});
            }
            if (Dot(Cross(b - a, c - a), normal) >= 0)
            {
                mesh.indices.insert(mesh.indices.end(), {first, first + 1, first + 2, first, first + 2, first + 3});
            }
            else
            {
                mesh.indices.insert(mesh.indices.end(), {first, first + 2, first + 1, first, first + 3, first + 2});
            }
        }

        // A triangle of the floor or the rim, wound to face up.
        void Tri(ModelMesh& mesh, Vec3 a, Vec3 b, Vec3 c, Vec3 color)
        {
            const auto first = static_cast<uint32_t>(mesh.vertices.size());
            for (const Vec3& p : {a, b, c})
            {
                mesh.vertices.push_back({{p.x, p.y, p.z}, {0, 1, 0}, {color.x, color.y, color.z}});
            }
            if (Cross(b - a, c - a).y >= 0)
            {
                mesh.indices.insert(mesh.indices.end(), {first, first + 1, first + 2});
            }
            else
            {
                mesh.indices.insert(mesh.indices.end(), {first, first + 2, first + 1});
            }
        }

        std::shared_ptr<const ModelMesh> MakeWellMesh(bool dark)
        {
            const Vec3 stone = dark ? Vec3{0.34f, 0.38f, 0.47f} : Vec3{0.58f, 0.63f, 0.72f};
            const Vec3 rim = dark ? Vec3{0.55f, 0.95f, 1.0f} : Vec3{0.25f, 0.8f, 0.95f};
            const Vec3 shaft = dark ? Vec3{0.2f, 0.85f, 1.0f} : Vec3{0.15f, 0.7f, 0.95f};
            auto mesh = std::make_shared<ModelMesh>();
            for (int i = 0; i < Segments; ++i)
            {
                const float a0 = 2 * Pi * static_cast<float>(i) / Segments;
                const float a1 = 2 * Pi * static_cast<float>(i + 1) / Segments;
                const Vec3 d0{std::cos(a0), 0, std::sin(a0)}, d1{std::cos(a1), 0, std::sin(a1)};
                const Vec3 mid = Normalize(d0 + d1);
                const Vec3 up{0, 1, 0};
                // The outside, the inside, and the rim between them; the floor of the shaft.
                Quad(*mesh, d0 * OuterRadius, d1 * OuterRadius, d1 * OuterRadius + up * Height, d0 * OuterRadius + up * Height, mid, stone);
                Quad(*mesh, d0 * InnerRadius + up * FloorHeight, d1 * InnerRadius + up * FloorHeight, d1 * InnerRadius + up * Height,
                    d0 * InnerRadius + up * Height, Vec3{0, 0, 0} - mid, shaft);
                Quad(*mesh, d0 * InnerRadius + up * Height, d1 * InnerRadius + up * Height, d1 * OuterRadius + up * Height, d0 * OuterRadius + up * Height, up, rim);
                Tri(*mesh, Vec3{0, FloorHeight, 0}, d0 * InnerRadius + up * FloorHeight, d1 * InnerRadius + up * FloorHeight, shaft);
            }
            mesh->size = {OuterRadius * 2, Height, OuterRadius * 2};
            mesh->colored = true;
            return mesh;
        }

        // The same well keeps the same mesh, so it is sent to the GPU once.
        std::shared_ptr<const ModelMesh> WellMesh(bool dark)
        {
            static std::shared_ptr<const ModelMesh> meshes[2];
            auto& mesh = meshes[dark ? 1 : 0];
            if (!mesh)
            {
                mesh = MakeWellMesh(dark);
            }
            return mesh;
        }
    }

    void WebPart::Build(LandContext& context, LandGeometry& out) const
    {
        if (!m_on)
        {
            return;
        }
        const Vec3 center = LocalStationCenter(context.district);
        const float x = center.x + WellX, z = center.z + WellZ;
        const float base = LocalScale().padHeight;
        AddModelInstance(out, WellMesh(context.dark), {{x, base, z}, 1, {1, 1, 1}, Glow});

        out.boxes.push_back({{x - OuterRadius - PickMargin, base, z - OuterRadius - PickMargin},
            {x + OuterRadius + PickMargin, base + Height, z + OuterRadius + PickMargin},
            {"Terminals in the browser", m_detail, {x, base + Height, z}, 0, WebBeaconUri}});
    }
}
