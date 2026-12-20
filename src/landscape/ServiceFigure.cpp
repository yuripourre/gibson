#include "ServiceFigure.h"

#include "FigureBuild.h"
#include "FigureFiles.h"

#include <glib.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <vector>

namespace Gibson
{
    namespace
    {
        // The worker's body and face (WorkerFigure.cpp), lifted onto legs.
        constexpr float Lift = 0.16f;
        constexpr Vec3 BodyColor{0.17f, 0.17f, 0.20f};
        constexpr Vec3 FaceColor{0.93f, 0.90f, 0.82f};
        constexpr Vec3 EyeColor{0.07f, 0.07f, 0.09f};
        constexpr Vec3 ShineColor{1.0f, 1.0f, 1.0f};
        constexpr Vec3 Pale{0.86f, 0.82f, 0.70f};
        constexpr Vec3 PaleDark{0.52f, 0.49f, 0.42f};
        // Gray, so the helmet's trim needs no gray copy.
        constexpr Vec3 Inside{0.09f, 0.09f, 0.09f};
        constexpr Vec3 LampRim{0.94f, 0.94f, 0.94f};
        // The helmet and the boots are tinted: these are shades of white.
        constexpr Vec3 HelmetShade{0.88f, 0.88f, 0.88f};
        constexpr Vec3 SeamShade{0.55f, 0.55f, 0.55f};
        constexpr Vec3 BootShade{0.86f, 0.86f, 0.86f};
        // White, so the instance tint is the status color.
        constexpr Vec3 LampWhite{1, 1, 1};

        // The helmet: its wall comes down to just over the eyes, higher in a
        // rounded notch between them, and flares a little up to a broad crown.
        constexpr float EyeTop = 0.43f + Lift + 0.08f;
        // Raised a little off the head, so its top stays clear inside the crown.
        constexpr float HelmetLift = 0.03f;
        constexpr float Rim = EyeTop - 0.025f + HelmetLift;
        constexpr float Notch = 0.05f;
        constexpr float NotchHalfAngle = 0.13f;
        constexpr float WallTop = 0.82f + HelmetLift;
        constexpr float Crown = 0.17f;
        constexpr float HelmetRadius = 0.405f;
        constexpr float Flare = 0.012f;
        constexpr int HelmetSides = 40;
        constexpr int WallRows = 5;
        constexpr int CrownRows = 8;
        // The lamp, in the middle of the front, over the seam and the notch, facing ahead.
        constexpr float SeamDrop = 0.035f;
        constexpr float LampRimRadius = 0.064f;
        constexpr float LampRimDepth = 0.03f;
        constexpr Vec3 LampRadius{0.048f, 0.048f, 0.02f};

        constexpr int Slices = 20;
        constexpr int Stacks = 12;

        // Rec. 601 weights, so a gray body keeps the same light and dark as the colored one.
        constexpr float LumaRed = 0.299f;
        constexpr float LumaGreen = 0.587f;
        constexpr float LumaBlue = 0.114f;
        constexpr float LabelHeight = 0.24f;
        constexpr float LabelGap = 0.16f;
        constexpr float PickHalf = 0.42f;
        constexpr float FigureTop = WallTop + Crown;
        // The decal on the crown: the crown is nearly flat this far out from the middle, and the mark rests a hair above it.
        constexpr float DecalSize = 0.3f;
        constexpr float DecalLift = 0.004f;
        constexpr Vec3 DecalColor{0.09f, 0.09f, 0.09f};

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

        // A rotation, by its columns: where x, y and z go.
        struct Turn
        {
            Vec3 x{1, 0, 0};
            Vec3 y{0, 1, 0};
            Vec3 z{0, 0, 1};

            Vec3 operator()(Vec3 v) const { return x * v.x + y * v.y + z * v.z; }
        };

        // A cylinder's axis (y), turned to point across (x) or toward the front (z).
        constexpr Turn Across{{0, -1, 0}, {1, 0, 0}, {0, 0, 1}};
        constexpr Turn Forward{{1, 0, 0}, {0, 0, 1}, {0, -1, 0}};

        void Push(ModelMesh& mesh, Vec3 position, Vec3 normal, Vec3 color)
        {
            ModelVertex vertex{};
            vertex.position[0] = position.x;
            vertex.position[1] = position.y;
            vertex.position[2] = position.z;
            const Vec3 n = Length(normal) > 0 ? Normalize(normal) : Vec3{0, 1, 0};
            vertex.normal[0] = n.x;
            vertex.normal[1] = n.y;
            vertex.normal[2] = n.z;
            vertex.color[0] = color.x;
            vertex.color[1] = color.y;
            vertex.color[2] = color.z;
            mesh.vertices.push_back(vertex);
        }

        Vec3 At(const ModelMesh& mesh, uint32_t i, int what)
        {
            const float* v = what == 0 ? mesh.vertices[i].position : mesh.vertices[i].normal;
            return {v[0], v[1], v[2]};
        }

        // A triangle, turned to be counter-clockwise seen from where its normals point.
        void Triangle(ModelMesh& mesh, uint32_t a, uint32_t b, uint32_t c)
        {
            const Vec3 pa = At(mesh, a, 0);
            const Vec3 facing = Cross(At(mesh, b, 0) - pa, At(mesh, c, 0) - pa);
            const Vec3 normals = At(mesh, a, 1) + At(mesh, b, 1) + At(mesh, c, 1);
            if (Dot(facing, normals) < 0)
            {
                std::swap(b, c);
            }
            mesh.indices.insert(mesh.indices.end(), {a, b, c});
        }

        // A grid of rows of `columns` points each, joined row to row and closed around.
        void Band(ModelMesh& mesh, uint32_t first, int rows, int columns)
        {
            for (int i = 0; i + 1 < rows; ++i)
            {
                for (int j = 0; j < columns; ++j)
                {
                    const uint32_t a = first + i * columns + j;
                    const uint32_t b = first + i * columns + (j + 1) % columns;
                    Triangle(mesh, a, b, b + columns);
                    Triangle(mesh, a, b + columns, a + columns);
                }
            }
        }

        void Ellipsoid(ModelMesh& mesh, Vec3 center, Vec3 radius, Vec3 color, Turn turn = {}, int slices = Slices, int stacks = Stacks)
        {
            const uint32_t first = static_cast<uint32_t>(mesh.vertices.size());
            for (int stack = 0; stack <= stacks; ++stack)
            {
                const float phi = Pi * static_cast<float>(stack) / stacks;
                for (int slice = 0; slice < slices; ++slice)
                {
                    const float theta = 2 * Pi * static_cast<float>(slice) / slices;
                    const Vec3 unit{std::sin(phi) * std::sin(theta), std::cos(phi), std::sin(phi) * std::cos(theta)};
                    const Vec3 local{unit.x * radius.x, unit.y * radius.y, unit.z * radius.z};
                    const Vec3 normal{unit.x / radius.x, unit.y / radius.y, unit.z / radius.z};
                    Push(mesh, center + turn(local), turn(normal), color);
                }
            }
            Band(mesh, first, stacks + 1, slices);
        }

        // Upright along the turned y, `height` long through `center`; its sides and caps each optional.
        void Cylinder(ModelMesh& mesh, Vec3 center, float radius, float height, Vec3 color, Turn turn = {}, int sides = 16, bool wall = true,
            bool top = true, bool bottom = true, Vec3 capColor = {-1, -1, -1})
        {
            const Vec3 cap = capColor.x < 0 ? color : capColor;
            if (wall)
            {
                const uint32_t first = static_cast<uint32_t>(mesh.vertices.size());
                for (const float y : {-height / 2, height / 2})
                {
                    for (int k = 0; k < sides; ++k)
                    {
                        const float a = 2 * Pi * static_cast<float>(k) / sides;
                        const Vec3 out{std::sin(a), 0, std::cos(a)};
                        Push(mesh, center + turn(out * radius + Vec3{0, y, 0}), turn(out), color);
                    }
                }
                Band(mesh, first, 2, sides);
            }
            for (const float sign : {1.0f, -1.0f})
            {
                if ((sign > 0 && !top) || (sign < 0 && !bottom))
                {
                    continue;
                }
                const uint32_t middle = static_cast<uint32_t>(mesh.vertices.size());
                const Vec3 up = turn(Vec3{0, sign, 0});
                Push(mesh, center + turn(Vec3{0, sign * height / 2, 0}), up, cap);
                for (int k = 0; k < sides; ++k)
                {
                    const float a = 2 * Pi * static_cast<float>(k) / sides;
                    Push(mesh, center + turn(Vec3{std::sin(a) * radius, sign * height / 2, std::cos(a) * radius}), up, cap);
                }
                for (int k = 0; k < sides; ++k)
                {
                    Triangle(mesh, middle, middle + 1 + k, middle + 1 + (k + 1) % sides);
                }
            }
        }

        // The helmet's lower edge going round (0 is the front): a rounded notch over the eyes' bridge.
        float RimY(float theta)
        {
            const float t = std::fabs(std::remainder(theta, 2 * Pi)) / NotchHalfAngle;
            return Rim + Notch * std::max(0.0f, 1 - t * t);
        }

        // The helmet's wall's radius at height `y` (it flares a little going up).
        float WallRadius(float theta, float y)
        {
            const float low = RimY(theta);
            return HelmetRadius + Flare * (y - low) / (WallTop - low);
        }

        // The helmet's surface, row by row from its lower edge over the crown to
        // the hole, `HelmetSides` points a row; `scale` draws it in a little.
        std::vector<Vec3> HelmetGrid(float scale)
        {
            std::vector<Vec3> grid;
            const float top = HelmetRadius + Flare;
            for (int row = 0; row < WallRows + CrownRows; ++row)
            {
                for (int k = 0; k < HelmetSides; ++k)
                {
                    const float theta = 2 * Pi * static_cast<float>(k) / HelmetSides;
                    float r = 0, y = 0;
                    if (row < WallRows)
                    {
                        const float low = RimY(theta);
                        y = low + (WallTop - low) * static_cast<float>(row) / (WallRows - 1);
                        r = WallRadius(theta, y);
                    }
                    else
                    {
                        // A full quarter round, a little squared: the crown is broad.
                        const float a = Pi / 2 * static_cast<float>(row - WallRows + 1) / CrownRows;
                        r = top * std::pow(std::max(0.0f, std::cos(a)), 0.7f);
                        y = WallTop + Crown * std::pow(std::sin(a), 0.85f);
                    }
                    grid.push_back({r * scale * std::sin(theta), y, r * scale * std::cos(theta)});
                }
            }
            return grid;
        }

        // The grid as a surface, its normals out (or in) from the finite differences around and up it.
        void Surface(ModelMesh& mesh, const std::vector<Vec3>& grid, Vec3 color, bool outward)
        {
            const int rows = static_cast<int>(grid.size()) / HelmetSides;
            const uint32_t first = static_cast<uint32_t>(mesh.vertices.size());
            auto point = [&](int row, int k) { return grid[row * HelmetSides + (k + HelmetSides) % HelmetSides]; };
            for (int row = 0; row < rows; ++row)
            {
                for (int k = 0; k < HelmetSides; ++k)
                {
                    const Vec3 around = point(row, k + 1) - point(row, k - 1);
                    const Vec3 up = point(std::min(row + 1, rows - 1), k) - point(std::max(row - 1, 0), k);
                    const Vec3 normal = Cross(around, up);
                    Push(mesh, point(row, k), outward ? normal : normal * -1.0f, color);
                }
            }
            Band(mesh, first, rows, HelmetSides);
        }

        void Finish(ModelMesh& mesh)
        {
            float reachX = 0, reachZ = 0, top = 0;
            for (const ModelVertex& vertex : mesh.vertices)
            {
                reachX = std::max(reachX, std::fabs(vertex.position[0]));
                reachZ = std::max(reachZ, std::fabs(vertex.position[2]));
                top = std::max(top, vertex.position[1]);
            }
            mesh.size = {reachX * 2, top, reachZ * 2};
            mesh.colored = true;
        }

        // The same shape, with the hue taken out of every vertex.
        std::shared_ptr<const ModelMesh> Desaturated(const ModelMesh& colored)
        {
            auto mesh = std::make_shared<ModelMesh>(colored);
            for (ModelVertex& vertex : mesh->vertices)
            {
                const float luma = vertex.color[0] * LumaRed + vertex.color[1] * LumaGreen + vertex.color[2] * LumaBlue;
                vertex.color[0] = vertex.color[1] = vertex.color[2] = luma;
            }
            return mesh;
        }

        ServiceFigureMeshes Build()
        {
            ModelMesh body, helmet, trim, boots, lamp;

            // The worker's body and face: a round dark body, a pale plate, big eyes and their shines.
            Ellipsoid(body, {0, 0.42f + Lift, 0}, {0.36f, 0.34f, 0.32f}, BodyColor, {}, 24, 14);
            Ellipsoid(body, {0, 0.40f + Lift, 0.17f}, {0.26f, 0.20f, 0.16f}, FaceColor);
            for (const float x : {-0.09f, 0.09f})
            {
                Ellipsoid(body, {x, 0.43f + Lift, 0.305f}, {0.055f, 0.08f, 0.035f}, EyeColor, {}, 16, 10);
            }
            for (const float x : {-0.075f, 0.105f})
            {
                Ellipsoid(body, {x, 0.465f + Lift, 0.335f}, {0.016f, 0.016f, 0.01f}, ShineColor, {}, 8, 5);
            }
            // Bolts for ears, low on the body's sides, and short legs.
            for (const float sign : {-1.0f, 1.0f})
            {
                Cylinder(body, {sign * 0.355f, 0.50f, 0}, 0.055f, 0.07f, Pale, Across, 16, true, true, true, PaleDark);
                Cylinder(body, {sign * 0.393f, 0.50f, 0}, 0.025f, 0.008f, BodyColor, Across, 12);
                Cylinder(body, {sign * 0.18f, 0.27f, 0}, 0.04f, 0.16f, Pale, {}, 12, true, false, false);
            }

            // The helmet, its dark inside and the lip between them, and the hole at the top.
            const std::vector<Vec3> outer = HelmetGrid(1.0f);
            std::vector<Vec3> inner = HelmetGrid(0.96f);
            for (Vec3& point : inner)
            {
                point.y = std::min(point.y, WallTop + Crown - 0.02f);
            }
            Surface(helmet, outer, HelmetShade, true);
            Surface(trim, inner, Inside, false);
            const uint32_t lip = static_cast<uint32_t>(helmet.vertices.size());
            for (const std::vector<Vec3>* ring : {static_cast<const std::vector<Vec3>*>(&inner), &outer})
            {
                for (int k = 0; k < HelmetSides; ++k)
                {
                    Push(helmet, (*ring)[k], {0, -1, 0}, SeamShade);
                }
            }
            Band(helmet, lip, 2, HelmetSides);

            // A seam round the wall under the crown.
            const float seamY = WallTop - SeamDrop;
            Cylinder(helmet, {0, seamY, 0}, WallRadius(Pi, seamY) + 0.004f, 0.012f, SeamShade, {}, HelmetSides, true, false, false);

            // The lamp in a pale rim, set into the wall deep enough that the wall's curve leaves no gap behind it.
            const float front = WallRadius(0, seamY) + 0.008f;
            Cylinder(trim, {0, seamY, front - LampRimDepth / 2}, LampRimRadius, LampRimDepth, LampRim, Forward, 20, true, true, false);
            Ellipsoid(lamp, {0, seamY, front + 0.004f}, LampRadius, LampWhite, {}, 16, 8);

            // Round boots with dark openings.
            for (const float sign : {-1.0f, 1.0f})
            {
                const float x = sign * 0.18f;
                Ellipsoid(boots, {x, 0.095f, 0.05f}, {0.13f, 0.095f, 0.2f}, BootShade, {}, 20, 10);
                Cylinder(boots, {x, 0.175f, 0}, 0.095f, 0.05f, BootShade, {}, 24, true, false, false);
                Cylinder(body, {x, 0.175f, 0}, 0.095f, 0.05f, Inside, {}, 24, false, true, false);
            }

            ServiceFigureMeshes meshes;
            for (ModelMesh* mesh : {&body, &helmet, &trim, &boots, &lamp})
            {
                Finish(*mesh);
            }
            meshes.bodyGray = Desaturated(body);
            meshes.body = std::make_shared<const ModelMesh>(std::move(body));
            meshes.helmet = std::make_shared<const ModelMesh>(std::move(helmet));
            meshes.helmetTrim = std::make_shared<const ModelMesh>(std::move(trim));
            meshes.boots = std::make_shared<const ModelMesh>(std::move(boots));
            meshes.lamp = std::make_shared<const ModelMesh>(std::move(lamp));
            return meshes;
        }

        ModelInstance Instance(float x, float y, float z, float scale, Vec3 tint, float glow = 0, float yaw = 0)
        {
            return {{x, y, z}, scale, {tint.x, tint.y, tint.z}, glow, yaw};
        }

        struct ServiceAssets
        {
            ServiceFigureMeshes meshes;
            float sink{Rim};
            float top{FigureTop};
        };

        float Number(const FigureSpec& spec, const char* key, float fallback)
        {
            const auto found = spec.numbers.find(key);
            return found == spec.numbers.end() ? fallback : found->second;
        }

        ServiceAssets LoadAssets()
        {
            ServiceAssets assets;
            const FigureSpec spec = LoadFigureSpec("services/figure/figure.ini");
            assets.sink = Number(spec, "sink", Rim);
            assets.top = Number(spec, "top", FigureTop);
            const auto file = [&](const char* key) {
                const auto found = spec.files.find(key);
                return found == spec.files.end() ? std::string() : found->second;
            };
            if (const std::shared_ptr<const ModelMesh> body = LoadFigureMesh(file("body")))
            {
                assets.meshes.bodyGray = Desaturated(*body);
                assets.meshes.body = body;
            }
            assets.meshes.helmet = LoadFigureMesh(file("helmet"));
            assets.meshes.helmetTrim = LoadFigureMesh(file("trim"));
            assets.meshes.boots = LoadFigureMesh(file("boots"));
            assets.meshes.lamp = LoadFigureMesh(file("lamp"));
            return assets;
        }

        const ServiceAssets& Assets()
        {
            static const ServiceAssets assets = LoadAssets();
            return assets;
        }
    }

    ServiceFigureMeshes MakeServiceFigureMeshes()
    {
        return Build();
    }

    const ServiceFigureMeshes& ServiceFigure()
    {
        return Assets().meshes;
    }

    Vec3 ServiceBodyColor(const std::string& name)
    {
        return BodyColors[g_str_hash(name.c_str()) % BodyColors.size()];
    }

    std::string ServiceHatIcon(const std::string& name)
    {
        // Exact unit names first, then a name that continues with '-' or '_' (nvidia-*, intel_*, dbus-broker,
        // flatpak-*, keyd-*, systemd-*). The stem may start the name, or follow a dot (org.freedesktop.intel_lpmd).
        // Which picture that is comes from data/services/*.ini.
        static const std::vector<HatRule> rules = LoadHatRules();
        static std::map<std::string, std::string> found;
        std::string key = name;
        if (key.size() > 8 && key.compare(key.size() - 8, 8, ".service") == 0)
        {
            key.resize(key.size() - 8);
        }
        if (const auto cached = found.find(key); cached != found.end())
        {
            return cached->second;
        }
        std::string file;
        for (const HatRule& rule : rules)
        {
            if (std::find(rule.units.begin(), rule.units.end(), key) != rule.units.end())
            {
                file = rule.icon;
                break;
            }
        }
        if (file.empty())
        {
            for (const HatRule& rule : rules)
            {
                if (rule.prefix.empty())
                {
                    continue;
                }
                const size_t length = rule.prefix.size();
                bool prefixed = false;
                for (size_t at = 0; at != std::string::npos && !prefixed; at = key.find('.', at), at = at == std::string::npos ? at : at + 1)
                {
                    prefixed = key.size() > at + length && key.compare(at, length, rule.prefix) == 0 && (key[at + length] == '-' || key[at + length] == '_');
                }
                if (prefixed)
                {
                    file = rule.icon;
                    break;
                }
            }
        }
        found[key] = file;
        return file;
    }

    float ServiceHelmetSink()
    {
        return Assets().sink;
    }

    void AddServiceFigure(LandGeometry& out, float x, float y, float z, float height, Vec3 color, Vec3 status, bool gray, bool resting, bool dark,
        const std::string& name, const std::string& detail, float yaw, float lift)
    {
        const ServiceAssets& assets = Assets();
        const ServiceFigureMeshes& meshes = assets.meshes;
        const Vec3 shell = gray ? ServiceGray : color;
        const Vec3 plain = gray ? ServiceGray : Vec3{1, 1, 1};
        // Resting, the helmet lies on its rim: everything sinks by the rim's height, and the rest is not drawn.
        const float at = resting ? y - height * assets.sink : y;
        if (!resting)
        {
            if (const auto& body = gray ? meshes.bodyGray : meshes.body)
            {
                AddModelInstance(out, body, Instance(x, at, z, height, plain, 0, yaw));
            }
            if (meshes.boots)
            {
                AddModelInstance(out, meshes.boots, Instance(x, at, z, height, shell, 0, yaw));
            }
        }
        if (meshes.helmet)
        {
            AddModelInstance(out, meshes.helmet, Instance(x, at, z, height, shell, 0, yaw));
        }
        if (meshes.helmetTrim)
        {
            AddModelInstance(out, meshes.helmetTrim, Instance(x, at, z, height, plain, 0, yaw));
        }
        // Never gray, and never glowing: a model's glow fades its color toward white.
        if (meshes.lamp)
        {
            AddModelInstance(out, meshes.lamp, Instance(x, at, z, height, status, 0, yaw));
        }
        const float half = height * PickHalf;
        out.shadows.push_back({{x, z}, {half, half}, half, 0.35f / (1 + lift * 1.5f), 0.2f + lift * 0.3f, y - lift});
        const Vec3 label = gray ? TextColorsFor(dark).muted : PaletteFor(dark).subtext;
        out.labels.push_back({ShortLabel(name), x, z + height * 0.28f + LabelGap, height * LabelHeight, label, 1});
        const float top = at + height * assets.top;
        if (const std::string icon = ServiceHatIcon(name); !icon.empty())
        {
            // Lying on the crown, its top edge toward the back, turned with the figure.
            const float s = std::sin(yaw);
            const float c = std::cos(yaw);
            const float size = height * DecalSize;
            LandIcon decal{"gibson-hat-" + icon, x, top + DecalLift, z, size, icon, {}, 1.0f, DecalColor, true};
            decal.flat = true;
            decal.axisU = {c, 0, -s};
            decal.axisV = {-s, 0, -c};
            out.icons.push_back(decal);
        }
        out.boxes.push_back({{x - half, y, z - half}, {x + half, top, z + half}, {name, detail, {x, top, z}, 0, {}, {}, name}});
    }
}
