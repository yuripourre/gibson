#include "ServiceFigure.h"

#include <glib.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace Gibson
{
    namespace
    {
        // The same tessellation as the worker figures.
        constexpr int Slices = 20;
        constexpr int Stacks = 12;

        constexpr Vec3 BodyWhite{1, 1, 1};
        constexpr Vec3 CapWhite{0.97f, 0.97f, 0.97f};
        constexpr Vec3 EyeColor{0.07f, 0.07f, 0.09f};
        constexpr Vec3 ShineColor{1.0f, 1.0f, 1.0f};
        constexpr Vec3 MouthColor{0.32f, 0.08f, 0.14f};
        constexpr Vec3 CheekPink{1.0f, 0.62f, 0.72f};
        constexpr Vec3 BootShade{0.72f, 0.72f, 0.72f};

        // A big round head on a small round body: the face is fitted to the head's front.
        constexpr Vec3 HeadCenter{0, 0.50f, 0};
        constexpr Vec3 HeadRadius{0.27f, 0.25f, 0.25f};

        // Rec. 601 weights, so a gray face keeps the same light and dark as the colored one.
        constexpr float LumaRed = 0.299f;
        constexpr float LumaGreen = 0.587f;
        constexpr float LumaBlue = 0.114f;
        constexpr float LabelHeight = 0.24f;
        constexpr float LabelGap = 0.16f;
        constexpr float PickHalf = 0.30f;
        constexpr float FigureTop = 0.86f;

        // Saturated, and far enough apart to tell two services side by side.
        constexpr std::array<Vec3, 8> BodyColors{{
            Hex(0x3fe6ff),
            Hex(0xff4fd8),
            Hex(0xff9a3c),
            Hex(0x3ee08a),
            Hex(0x4f7dff),
            Hex(0xffd84a),
            Hex(0xff6f8e),
            Hex(0xa86bff),
        }};

        struct Ellipsoid
        {
            Vec3 center;
            Vec3 radius;
            Vec3 color;
            float minY{-1e9f};
            float maxY{1e9f};
        };

        void AddEllipsoid(ModelMesh& mesh, const Ellipsoid& shape)
        {
            const uint32_t first = static_cast<uint32_t>(mesh.vertices.size());
            for (int stack = 0; stack <= Stacks; ++stack)
            {
                const float phi = Pi * static_cast<float>(stack) / Stacks;
                float y = std::cos(phi);
                const float lowest = (shape.minY - shape.center.y) / shape.radius.y;
                const float highest = (shape.maxY - shape.center.y) / shape.radius.y;
                y = std::clamp(y, std::max(-1.0f, lowest), std::min(1.0f, highest));
                const float ring = std::sqrt(std::max(0.0f, 1 - y * y));
                for (int slice = 0; slice <= Slices; ++slice)
                {
                    const float theta = 2 * Pi * static_cast<float>(slice) / Slices;
                    const float ux = ring * std::sin(theta);
                    const float uz = ring * std::cos(theta);
                    ModelVertex vertex{};
                    vertex.position[0] = shape.center.x + ux * shape.radius.x;
                    vertex.position[1] = shape.center.y + y * shape.radius.y;
                    vertex.position[2] = shape.center.z + uz * shape.radius.z;
                    Vec3 normal{ux / shape.radius.x, y / shape.radius.y, uz / shape.radius.z};
                    const float length = std::sqrt(normal.x * normal.x + normal.y * normal.y + normal.z * normal.z);
                    normal = length > 0 ? normal * (1.0f / length) : Vec3{0, 1, 0};
                    vertex.normal[0] = normal.x;
                    vertex.normal[1] = normal.y;
                    vertex.normal[2] = normal.z;
                    vertex.color[0] = shape.color.x;
                    vertex.color[1] = shape.color.y;
                    vertex.color[2] = shape.color.z;
                    mesh.vertices.push_back(vertex);
                }
            }
            const uint32_t row = Slices + 1;
            for (uint32_t stack = 0; stack < Stacks; ++stack)
            {
                for (uint32_t slice = 0; slice < Slices; ++slice)
                {
                    const uint32_t a = first + stack * row + slice;
                    const uint32_t b = a + row;
                    mesh.indices.insert(mesh.indices.end(), {a, b, a + 1, a + 1, b, b + 1});
                }
            }
        }

        std::shared_ptr<const ModelMesh> Mesh(std::initializer_list<Ellipsoid> shapes)
        {
            auto mesh = std::make_shared<ModelMesh>();
            for (const Ellipsoid& shape : shapes)
            {
                AddEllipsoid(*mesh, shape);
            }
            float reachX = 0;
            float reachZ = 0;
            float top = 0;
            for (const ModelVertex& vertex : mesh->vertices)
            {
                reachX = std::max(reachX, std::fabs(vertex.position[0]));
                reachZ = std::max(reachZ, std::fabs(vertex.position[2]));
                top = std::max(top, vertex.position[1]);
            }
            mesh->size = {reachX * 2, top, reachZ * 2};
            mesh->colored = true;
            return mesh;
        }

        // The same shape, with the hue taken out of every vertex.
        std::shared_ptr<const ModelMesh> Desaturated(const std::shared_ptr<const ModelMesh>& colored)
        {
            auto mesh = std::make_shared<ModelMesh>(*colored);
            for (ModelVertex& vertex : mesh->vertices)
            {
                const float luma = vertex.color[0] * LumaRed + vertex.color[1] * LumaGreen + vertex.color[2] * LumaBlue;
                vertex.color[0] = luma;
                vertex.color[1] = luma;
                vertex.color[2] = luma;
            }
            return mesh;
        }

        // The point on the head's front at (x, y), pushed `sink` back into it.
        Vec3 OnHead(float x, float y, float sink)
        {
            const float ux = x / HeadRadius.x;
            const float uy = (y - HeadCenter.y) / HeadRadius.y;
            const float z = HeadRadius.z * std::sqrt(std::max(0.0f, 1 - ux * ux - uy * uy));
            return {x, y, HeadCenter.z + z - sink};
        }

        ServiceFigureMeshes Build()
        {
            ServiceFigureMeshes meshes;
            // A round head, a squat round body tucked under it and two stubby arms. All white, so the instance tint is the color.
            meshes.body = Mesh({
                {HeadCenter, HeadRadius, BodyWhite},
                {{0, 0.25f, 0}, {0.20f, 0.17f, 0.18f}, BodyWhite},
                {{-0.19f, 0.27f, 0.03f}, {0.06f, 0.085f, 0.06f}, BodyWhite},
                {{0.19f, 0.27f, 0.03f}, {0.06f, 0.085f, 0.06f}, BodyWhite},
            });
            // Big shiny eyes set low, rosy cheeks and a small open smile.
            const Vec3 eyeRadius{0.042f, 0.058f, 0.03f};
            const Vec3 shineRadius{0.016f, 0.018f, 0.01f};
            const Vec3 left = OnHead(-0.09f, 0.48f, 0.012f);
            const Vec3 right = OnHead(0.09f, 0.48f, 0.012f);
            const Vec3 shine{0.014f, 0.022f, 0.022f};
            const Vec3 cheekRadius{0.05f, 0.03f, 0.02f};
            const Vec3 mouth = OnHead(0, 0.415f, 0.012f);
            meshes.face = Mesh({
                {left, eyeRadius, EyeColor},
                {right, eyeRadius, EyeColor},
                {left + shine, shineRadius, ShineColor},
                {right + shine, shineRadius, ShineColor},
                {OnHead(-0.165f, 0.42f, 0.012f), cheekRadius, CheekPink},
                {OnHead(0.165f, 0.42f, 0.012f), cheekRadius, CheekPink},
                // The lower half of a small ellipsoid: a "D" on its side.
                {mouth, {0.034f, 0.026f, 0.02f}, MouthColor, -1e9f, mouth.y},
            });
            meshes.faceGray = Desaturated(meshes.face);
            // Round boots, a shade of the figure's color, standing on the floor.
            meshes.boots = Mesh({
                {{-0.10f, 0.06f, 0.05f}, {0.09f, 0.06f, 0.11f}, BootShade},
                {{0.10f, 0.06f, 0.05f}, {0.09f, 0.06f, 0.11f}, BootShade},
            });
            // A nurse cap: a soft crown over the top of the head and a band standing up at its front.
            meshes.cap = Mesh({
                {{0, 0.69f, -0.02f}, {0.175f, 0.10f, 0.165f}, CapWhite, 0.69f},
                {{0, 0.765f, 0.095f}, {0.165f, 0.085f, 0.035f}, CapWhite},
            });
            // White, so the instance tint is the status color (or gray, with the rest of the figure).
            meshes.cross = Mesh({
                {{0, 0.775f, 0.128f}, {0.016f, 0.048f, 0.01f}, BodyWhite},
                {{0, 0.775f, 0.128f}, {0.048f, 0.016f, 0.01f}, BodyWhite},
            });
            return meshes;
        }

        ModelInstance Instance(float x, float y, float z, float scale, Vec3 tint)
        {
            return {{x, y, z}, scale, {tint.x, tint.y, tint.z}, 0};
        }
    }

    const ServiceFigureMeshes& ServiceFigure()
    {
        static const ServiceFigureMeshes meshes = Build();
        return meshes;
    }

    Vec3 ServiceBodyColor(const std::string& name)
    {
        return BodyColors[g_str_hash(name.c_str()) % BodyColors.size()];
    }

    void AddServiceFigure(LandGeometry& out, float x, float y, float z, float height, Vec3 body, Vec3 cross, bool gray, bool dark, const std::string& name,
        const std::string& detail)
    {
        const ServiceFigureMeshes& meshes = ServiceFigure();
        const Vec3 plain{1, 1, 1};
        const Vec3 cloth = gray ? NurseGray : body;
        const Vec3 mark = gray ? NurseGray : cross;
        const Vec3 skin = gray ? NurseGray : plain;
        AddModelInstance(out, meshes.body, Instance(x, y, z, height, cloth));
        AddModelInstance(out, gray ? meshes.faceGray : meshes.face, Instance(x, y, z, height, skin));
        AddModelInstance(out, meshes.boots, Instance(x, y, z, height, cloth));
        AddModelInstance(out, meshes.cap, Instance(x, y, z, height, skin));
        AddModelInstance(out, meshes.cross, Instance(x, y, z, height, mark));
        const float half = height * PickHalf;
        out.shadows.push_back({{x, z}, {half, half}, half, 0.35f, 0.2f, y});
        const Vec3 label = gray ? TextColorsFor(dark).muted : PaletteFor(dark).subtext;
        out.labels.push_back({ShortLabel(name), x, z + height * 0.28f + LabelGap, height * LabelHeight, label, 1});
        const float top = y + height * FigureTop;
        out.boxes.push_back({{x - half, y, z - half}, {x + half, top, z + half}, {name, detail, {x, top, z}}});
    }
}
