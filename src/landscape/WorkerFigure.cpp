#include "WorkerFigure.h"

#include "FigureBuild.h"
#include "FigureFiles.h"
#include "Peer.h"

#include <glib.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <utility>

namespace Gibson
{
    namespace
    {
        constexpr int Slices = 20;
        constexpr int Stacks = 12;
        // The figure's footprint and height (the hat's top), for culling.
        constexpr Vec3 FigureSize{0.9f, 0.925f, 0.9f};

        constexpr Vec3 BodyColor{0.17f, 0.17f, 0.20f};
        constexpr Vec3 FaceColor{0.93f, 0.90f, 0.82f};
        constexpr Vec3 EyeColor{0.07f, 0.07f, 0.09f};
        constexpr Vec3 ShineColor{1.0f, 1.0f, 1.0f};
        // The hat mesh is tinted: these are shades of white.
        constexpr Vec3 DomeShade{0.95f, 0.95f, 0.95f};
        constexpr Vec3 BrimShade{0.85f, 0.85f, 0.85f};
        constexpr Vec3 StripeShade{0.45f, 0.45f, 0.45f};
        constexpr Vec3 BootShade{0.72f, 0.72f, 0.72f};
        // The plus on the hat's front is white, tinted by the worker's cross color.
        constexpr Vec3 MarkColor = ShineColor;

        // The hat: its dome sits on the brim at BrimY.
        constexpr float BrimY = 0.585f;
        constexpr float BrimThickness = 0.035f;
        constexpr Vec3 DomeRadius{0.40f, 0.34f, 0.38f};
        // The plus's strokes and the stripe around the hat are this wide. The
        // stripe keeps a margin above the brim; the plus sits on its front,
        // and the stripe stops a stroke's width short of it on both sides.
        constexpr float Stroke = 0.05f;
        constexpr float StripeMargin = 0.09f;
        constexpr float PlusHalfLength = 0.07f;
        constexpr float PlusGap = Stroke;
        // Laid over the dome, a little proud of it so they do not flicker.
        constexpr float StripeLift = 1.008f;
        constexpr float PlusLift = 1.02f;

        // The default worker: a builder's yellow with a green plus (dark enough to read on it).
        constexpr Vec3 DefaultHat = Hex(0xffd84a);
        constexpr Vec3 DefaultCross = Hex(0x1e9e4a);
        // The update being installed: a clear red, apart from the pink among the others (not left to the name's hash).
        constexpr Vec3 UpdateHat = Hex(0xe5322d);
        // The same color as the bricks of the file drops waiting behind it (FileBrickColor).
        constexpr Vec3 TransferHat = Hex(0x34d3e6);
        // A job on the GPU, or a free GPU slot, of any worker: violet, kept out of
        // the hues below so it always means the GPU (orange is hot, everywhere).
        constexpr Vec3 GpuHat = Hex(0xa86bff);
        // Every other worker: saturated, so they read on the navy floor by
        // night and the pale board by day, far enough apart to tell side by
        // side, and none of them yellow or green (the default worker's),
        // violet (the GPU's) or orange (hot).
        constexpr std::array<Vec3, 4> HatColors{{
            Hex(0x3fe6ff), // cyan
            Hex(0xff4fd8), // magenta
            Hex(0x4f7dff), // electric blue
            Hex(0xff6f8e), // pink
        }};
        // Their plus: the body's dark, on every one of those.
        constexpr Vec3 DarkCross = BodyColor;

        struct Ellipsoid
        {
            Vec3 center;
            Vec3 radius;
            Vec3 color;
            // Only the part between these heights (world y) is made.
            float minY{-1e9f};
            float maxY{1e9f};
            // And only between these angles around y (0 faces +z).
            float minTheta{0};
            float maxTheta{2 * Pi};
        };

        // A latitude-longitude ellipsoid, cut to [minY, maxY] (rings outside are clamped onto the cut).
        void AddEllipsoid(ModelMesh& mesh, const Ellipsoid& shape)
        {
            const uint32_t first = static_cast<uint32_t>(mesh.vertices.size());
            for (int stack = 0; stack <= Stacks; ++stack)
            {
                // From the top (phi 0) to the bottom (phi pi).
                const float phi = Pi * static_cast<float>(stack) / Stacks;
                float y = std::cos(phi);
                const float lowest = (shape.minY - shape.center.y) / shape.radius.y;
                const float highest = (shape.maxY - shape.center.y) / shape.radius.y;
                y = std::clamp(y, std::max(-1.0f, lowest), std::min(1.0f, highest));
                const float ring = std::sqrt(std::max(0.0f, 1 - y * y));
                for (int slice = 0; slice <= Slices; ++slice)
                {
                    const float theta = shape.minTheta + (shape.maxTheta - shape.minTheta) * static_cast<float>(slice) / Slices;
                    const float ux = ring * std::sin(theta);
                    const float uz = ring * std::cos(theta);
                    ModelVertex vertex{};
                    vertex.position[0] = shape.center.x + ux * shape.radius.x;
                    vertex.position[1] = shape.center.y + y * shape.radius.y;
                    vertex.position[2] = shape.center.z + uz * shape.radius.z;
                    // The ellipsoid's normal: the unit sphere's, divided by the radii.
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
                    // Counter-clockwise seen from outside.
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
            mesh->size = FigureSize;
            mesh->colored = true;
            return mesh;
        }

        // Half the angle around the dome that spans `halfWidth` across its front at height `y`.
        float HalfAngle(float y, float halfWidth)
        {
            const float up = (y - BrimY) / DomeRadius.y;
            const float across = DomeRadius.x * StripeLift * std::sqrt(std::max(0.0f, 1 - up * up));
            return std::asin(std::min(1.0f, halfWidth / across));
        }

        // The dome's surface (raised by `lift`) between two heights, and between two angles around it (0 is the front).
        Ellipsoid OnDome(float lift, Vec3 color, float minY, float maxY, float fromAngle = -Pi, float toAngle = Pi)
        {
            return {{0, BrimY, 0}, DomeRadius * lift, color, minY, maxY, fromAngle, toAngle};
        }

        WorkerFigureMeshes Build()
        {
            WorkerFigureMeshes meshes;
            meshes.body = Mesh({
                {{0, 0.42f, 0}, {0.36f, 0.34f, 0.32f}, BodyColor},
                {{0, 0.40f, 0.17f}, {0.26f, 0.20f, 0.16f}, FaceColor},
                {{-0.09f, 0.43f, 0.305f}, {0.055f, 0.08f, 0.035f}, EyeColor},
                {{0.09f, 0.43f, 0.305f}, {0.055f, 0.08f, 0.035f}, EyeColor},
                {{-0.075f, 0.465f, 0.335f}, {0.016f, 0.016f, 0.01f}, ShineColor},
                {{0.105f, 0.465f, 0.335f}, {0.016f, 0.016f, 0.01f}, ShineColor},
            });
            meshes.boots = Mesh({
                {{-0.17f, 0.09f, 0.06f}, {0.14f, 0.09f, 0.18f}, BootShade},
                {{0.17f, 0.09f, 0.06f}, {0.14f, 0.09f, 0.18f}, BootShade},
            });
            const float stripeLow = BrimY + StripeMargin;
            const float stripeHigh = stripeLow + Stroke;
            const float plusY = (stripeLow + stripeHigh) / 2;
            // Where the stripe stops, either side of the plus.
            const float clear = HalfAngle(plusY, PlusHalfLength + PlusGap);
            meshes.hat = Mesh({
                OnDome(1.0f, DomeShade, BrimY, 1.0f),
                {{0, BrimY, 0.03f}, {0.44f, BrimThickness, 0.44f}, BrimShade},
                OnDome(StripeLift, StripeShade, stripeLow, stripeHigh, clear, 2 * Pi - clear),
            });
            const float upright = HalfAngle(plusY, Stroke / 2);
            const float across = HalfAngle(plusY, PlusHalfLength);
            meshes.mark = Mesh({
                // The upright stroke, then the crossing one along the stripe's band.
                OnDome(PlusLift, MarkColor, plusY - PlusHalfLength, plusY + PlusHalfLength, -upright, upright),
                OnDome(PlusLift, MarkColor, stripeLow, stripeHigh, -across, across),
            });
            return meshes;
        }

        ModelInstance Instance(float x, float y, float z, float scale, Vec3 tint, float glow, float yaw = 0)
        {
            return {{x, y, z}, scale, {tint.x, tint.y, tint.z}, glow, yaw};
        }

        Vec3 Mix(Vec3 a, Vec3 b, float t)
        {
            return a * (1 - t) + b * t;
        }

        struct WorkerAssets
        {
            WorkerFigureMeshes meshes;
            float brim{BrimY};
            float brimThickness{BrimThickness};
            float dome{DomeRadius.y};
            float height{FigureSize.y};
        };

        float Number(const FigureSpec& spec, const char* key, float fallback)
        {
            const auto found = spec.numbers.find(key);
            return found == spec.numbers.end() ? fallback : found->second;
        }

        WorkerAssets LoadAssets()
        {
            WorkerAssets assets;
            const FigureSpec spec = LoadFigureSpec("workers/figure/figure.ini");
            assets.brim = Number(spec, "brim", BrimY);
            assets.brimThickness = Number(spec, "brim-thickness", BrimThickness);
            assets.dome = Number(spec, "dome", DomeRadius.y);
            assets.height = Number(spec, "height", FigureSize.y);
            const auto file = [&](const char* key) {
                const auto found = spec.files.find(key);
                return found == spec.files.end() ? std::string() : found->second;
            };
            assets.meshes.body = LoadFigureMesh(file("body"));
            assets.meshes.boots = LoadFigureMesh(file("boots"));
            assets.meshes.hat = LoadFigureMesh(file("hat"));
            assets.meshes.mark = LoadFigureMesh(file("mark"));
            return assets;
        }

        const WorkerAssets& Assets()
        {
            static const WorkerAssets assets = LoadAssets();
            return assets;
        }
    }

    WorkerFigureMeshes MakeWorkerFigureMeshes()
    {
        return Build();
    }

    const WorkerFigureMeshes& WorkerFigure()
    {
        return Assets().meshes;
    }

    WorkerColors WorkerColorsOf(const std::string& worker, bool gpu)
    {
        if (worker == UpdateWorkerName)
        {
            return {UpdateHat, DarkCross};
        }
        if (worker == TransferWorkerName)
        {
            return {TransferHat, DarkCross};
        }
        if (gpu)
        {
            return {GpuHat, DarkCross};
        }
        if (worker == DefaultWorkerName)
        {
            return {DefaultHat, DefaultCross};
        }
        // FNV-1a over the name, mixed (splitmix64's finish): the same name, the same hue, on every computer.
        uint64_t hash = 0xcbf29ce484222325ull;
        for (const char c : worker)
        {
            hash = (hash ^ static_cast<unsigned char>(c)) * 0x100000001b3ull;
        }
        hash = (hash ^ (hash >> 30)) * 0xbf58476d1ce4e5b9ull;
        hash = (hash ^ (hash >> 27)) * 0x94d049bb133111ebull;
        hash ^= hash >> 31;
        return {HatColors[hash % HatColors.size()], DarkCross};
    }

    float WorkerFigureTop(WorkerPose pose)
    {
        // The dome's top, from the floor; a hat alone rests on its brim.
        const WorkerAssets& assets = Assets();
        const float domeTop = assets.brim + assets.dome;
        return (pose == WorkerPose::Busy ? domeTop : domeTop - (assets.brim - assets.brimThickness)) / assets.height;
    }

    void AddWorkerFigure(LandGeometry& out, float x, float y, float z, float height, const WorkerColors& colors, WorkerPose pose, float now,
        const Signals& signals, float raised, float yaw, float held)
    {
        constexpr float BobHertz = 1.4f;
        constexpr float NotReadyGrey = 0.7f;
        // Below this the body is hidden in the hat and under the floor: not drawn.
        constexpr float Hidden = 0.001f;
        const WorkerAssets& assets = Assets();
        const WorkerFigureMeshes& meshes = assets.meshes;
        Vec3 hat = colors.hat;
        Vec3 body{1, 1, 1};
        Vec3 mark = colors.cross;
        float lift = 0;
        switch (pose)
        {
        case WorkerPose::Busy:
            // At work: standing, bobbing.
            raised = 1;
            lift = height * WorkerBob * std::fabs(std::sin(now * Pi * BobHertz));
            break;
        case WorkerPose::Idle:
            break;
        case WorkerPose::NotReady:
            hat = Mix(hat, signals.stone, NotReadyGrey);
            body = {0.75f, 0.75f, 0.75f};
            mark = Mix(mark, signals.stone, NotReadyGrey);
            break;
        case WorkerPose::Away:
            // Grey like the rest of the island: the plus as dark as on any hat.
            hat = signals.stone;
            body = signals.stone * 1.6f;
            mark = {signals.stone.x * 1.6f * DarkCross.x, signals.stone.y * 1.6f * DarkCross.y, signals.stone.z * 1.6f * DarkCross.z};
            break;
        }
        // Lying, the hat rests on its brim; the body below it sinks into the hat and the floor.
        const float sink = height * (assets.brim - assets.brimThickness) * (1 - raised);
        const float at = y - sink + lift;
        if (raised > Hidden)
        {
            if (meshes.body)
            {
                AddModelInstance(out, meshes.body, Instance(x, at, z, height, body, 0, yaw));
            }
            if (meshes.boots)
            {
                AddModelInstance(out, meshes.boots, Instance(x, at, z, height, hat, 0, yaw));
            }
        }
        if (meshes.hat)
        {
            AddModelInstance(out, meshes.hat, Instance(x, at, z, height, hat, 0, yaw));
        }
        if (meshes.mark)
        {
            AddModelInstance(out, meshes.mark, Instance(x, at, z, height, mark, 0, yaw));
        }
        const float standing = std::clamp(raised, 0.0f, 1.0f);
        const float half = height * (0.45f - 0.05f * standing);
        out.shadows.push_back({{x, z}, {half, half}, half, (0.35f + 0.15f * standing) / (1 + held * 1.5f), 0.2f + 0.05f * standing + held * 0.3f, y - held});
    }
}
