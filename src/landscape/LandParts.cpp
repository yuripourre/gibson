#include "LandParts.h"

#include "Theme.h"

#include <glib.h>

#include <algorithm>
#include <cmath>

namespace Gibson
{
    namespace
    {
        // Distance back (-z) from the world's rear edge.
        constexpr float DistrictGap = 7;
    }

    District DistrictBehind(float centerX, float centerZ, float width, float depth)
    {
        return {centerX, centerZ - depth / 2 - DistrictGap, width};
    }

    BlockInstance Block(float x, float y, float z, float sx, float sy, float sz, Vec3 color)
    {
        return {{x, y, z}, {sx, std::max(0.001f, sy), sz}, {color.x, color.y, color.z}};
    }

    void AddModelInstance(LandGeometry& out, const std::shared_ptr<const ModelMesh>& mesh, const ModelInstance& instance)
    {
        for (ModelDrawBatch& batch : out.models)
        {
            if (batch.mesh == mesh)
            {
                batch.instances.push_back(instance);
                return;
            }
        }
        out.models.push_back({mesh, {instance}});
    }

    FlowInstance Flow(float x0, float z0, float x1, float z1, float width, FlowKind kind, float speed, float phase, Vec3 color, float alpha)
    {
        return {{x0, z0, x1, z1}, {width, static_cast<float>(kind), speed, phase}, {color.x, color.y, color.z, alpha}};
    }

    namespace
    {
        // The pad under (x, z) that a block at height `y` stands on or above, if any.
        const LandPad* PadUnder(const std::vector<LandPad>& pads, float x, float y, float z)
        {
            for (const LandPad& pad : pads)
            {
                if (x >= pad.minX && x <= pad.maxX && z >= pad.minZ && z <= pad.maxZ && y >= pad.height - 0.001f)
                {
                    return &pad;
                }
            }
            return nullptr;
        }
    }

    std::vector<ShadowInstance> LandShadows(const std::vector<BlockInstance>& blocks, const std::vector<LandPad>& pads)
    {
        constexpr float OnFloor = 0.01f;
        constexpr float MinHeight = 0.15f;
        constexpr float MinWidth = 0.12f;
        constexpr float MaxBlur = 0.8f;
        const Vec3 sun = SunDirection();
        const float dx = -sun.x / sun.y;
        const float dz = -sun.z / sun.y;

        std::vector<ShadowInstance> shadows;
        for (const BlockInstance& block : blocks)
        {
            const float width = block.scale[0], height = block.scale[1], depth = block.scale[2];
            const LandPad* pad = PadUnder(pads, block.position[0], block.position[1], block.position[2]);
            const float base = pad ? pad->height : 0;
            if (block.position[1] > base + OnFloor || height < MinHeight || std::min(width, depth) < MinWidth)
            {
                continue;
            }
            // The same shape as a file block's shadow (BuildShadows).
            const float reach = height * 0.3f;
            shadows.push_back({{block.position[0] + dx * reach, block.position[2] + dz * reach},
                {width / 2, depth / 2},
                std::min(width, depth) * 0.16f,
                std::min(1.0f, 0.55f + height * 0.12f),
                std::min(MaxBlur, 0.18f + height * 0.18f), base});
        }
        return shadows;
    }

    void AddPolyline(LandGeometry& out, const std::vector<Vec3>& points, float width, FlowKind kind, Vec3 color, float alpha)
    {
        constexpr float Same = 1e-5f;
        std::vector<Vec3> corners;
        for (const Vec3& point : points)
        {
            if (corners.empty() || std::hypot(point.x - corners.back().x, point.z - corners.back().z) > Same)
            {
                corners.push_back(point);
            }
        }
        const float half = width / 2;
        for (size_t i = 1; i < corners.size(); ++i)
        {
            const Vec3& a = corners[i - 1];
            const Vec3& b = corners[i];
            const float length = std::hypot(b.x - a.x, b.z - a.z);
            const float dx = (b.x - a.x) / length, dz = (b.z - a.z) / length;
            const float in = i > 1 ? half : 0;
            const float on = i + 1 < corners.size() ? half : 0;
            out.flows.push_back(Flow(a.x + dx * in, a.z + dz * in, b.x + dx * on, b.z + dz * on, width, kind, 0, 0, color, alpha));
        }
    }

    BlockInstance Lit(BlockInstance block, float emissive)
    {
        block.emissive = std::clamp(emissive, 0.0f, 1.0f);
        return block;
    }

    std::vector<GlowInstance> LandGlows(const std::vector<BlockInstance>& blocks, const std::vector<LandPad>& pads, float strength)
    {
        // Below this it would not show on the floor anyway.
        constexpr float Faintest = 0.2f;
        std::vector<GlowInstance> glows;
        for (const BlockInstance& block : blocks)
        {
            if (block.emissive < Faintest)
            {
                continue;
            }
            const float width = block.scale[0], depth = block.scale[2];
            const LandPad* pad = PadUnder(pads, block.position[0], block.position[1], block.position[2]);
            // Wide enough to reach past whatever the block stands on.
            // A wide pad's rim glows close around it rather than across the floor.
            constexpr float WidestSpread = 1.4f;
            const float blur = std::max(0.5f, std::min(std::max(width, depth) * 0.9f, WidestSpread)) + block.position[1] * 0.35f;
            glows.push_back({{block.position[0], block.position[2]},
                {width / 2, depth / 2},
                std::min(width, depth) * 0.16f,
                blur,
                {block.color[0], block.color[1], block.color[2], strength * block.emissive},
                pad ? pad->height : 0});
        }
        return glows;
    }

    Vec3 Lighten(Vec3 color, float amount)
    {
        return color + (Vec3{1, 1, 1} - color) * std::clamp(amount, 0.0f, 1.0f);
    }

    Vec3 LoadColor(const Signals& signals, float load)
    {
        return load <= 0.5f ? Lerp(signals.stone, signals.trace, load / 0.5f) : Lerp(signals.trace, signals.hot, (load - 0.5f) / 0.5f);
    }

    float StallLevel(double percent)
    {
        return percent < 1 ? 0 : std::min(1.0f, 0.5f + static_cast<float>(percent) / 40);
    }

        uint32_t Hash(const std::string& text, uint32_t seed)
    {
        uint32_t h = seed;
        for (unsigned char c : text)
        {
            h = (h ^ c) * 16777619u;
        }
        return h;
    }

    float Unit(uint32_t hash)
    {
        return static_cast<float>(hash % 10000) / 10000.0f;
    }

    void Snap(float& value, float target, float step)
    {
        if (std::fabs(target - value) >= step)
        {
            value = std::round(target / step) * step;
        }
    }

    std::string ShortLabel(const std::string& name)
    {
        constexpr long MaxLength = 13;
        if (g_utf8_strlen(name.c_str(), -1) <= MaxLength)
        {
            return name;
        }
        g_autofree char* start = g_utf8_substring(name.c_str(), 0, MaxLength - 1);
        return std::string(start) + "…";
    }

    std::string WithoutLeadingSymbols(const std::string& title)
    {
        const char* start = title.c_str();
        if (!g_utf8_validate(start, -1, nullptr))
        {
            return title;
        }
        const char* rest = start;
        while (*rest != '\0')
        {
            const gunichar c = g_utf8_get_char(rest);
            if (c < 0x80 || g_unichar_isalnum(c))
            {
                break;
            }
            rest = g_utf8_next_char(rest);
        }
        if (rest == start)
        {
            return title;
        }
        while (*rest == ' ')
        {
            ++rest;
        }
        return rest;
    }

    void MarkPart(LandGeometry& out, size_t firstBlock)
    {
        if (out.blocks.size() > firstBlock)
        {
            out.blockRanges.push_back(RangeAround(out.blocks, static_cast<uint32_t>(firstBlock),
                static_cast<uint32_t>(out.blocks.size() - firstBlock), 0.1f));
        }
    }

    void AssignSlots(std::vector<std::string>& slots, const std::vector<std::string>& names, size_t max)
    {
        slots.resize(max);
        for (std::string& slot : slots)
        {
            if (std::find(names.begin(), names.end(), slot) == names.end())
            {
                slot.clear();
            }
        }
        for (const std::string& name : names)
        {
            if (name.empty() || std::find(slots.begin(), slots.end(), name) != slots.end())
            {
                continue;
            }
            const auto free = std::find(slots.begin(), slots.end(), std::string{});
            if (free == slots.end())
            {
                break;
            }
            *free = name;
        }
    }

    std::vector<QuadInstance> QuadsForIcons(const std::vector<LandIcon>& icons, const std::map<std::string, ThumbImage::Tile>& tiles)
    {
        std::vector<QuadInstance> quads;
        for (const LandIcon& icon : icons)
        {
            const auto tile = tiles.find(icon.appId);
            if (tile == tiles.end())
            {
                continue;
            }
            const float aspect = tile->second.aspect;
            float w = aspect >= 1 ? icon.size : icon.size * aspect;
            float h = aspect >= 1 ? icon.size / aspect : icon.size;
            if (icon.fitWidth > 0 && icon.fitHeight > 0 && aspect > 0)
            {
                h = std::min(icon.fitHeight, icon.fitWidth / aspect);
                w = h * aspect;
            }
            const Vec3 u = icon.flat ? icon.axisU * (w / 2) : Vec3{w / 2, 0, 0};
            const Vec3 v = icon.flat ? icon.axisV * (h / 2) : Vec3{0, h / 2, 0};
            // A flat picture ignores the camera; the shader tells them apart by `billboard`.
            const float mode = icon.silhouette ? (icon.flat ? FlatSilhouetteQuad : SilhouetteQuad) : (icon.flat ? 0.0f : BillboardQuad);
            quads.push_back({{icon.x, icon.y, icon.z}, {u.x, u.y, u.z}, {v.x, v.y, v.z},
                {tile->second.u0, tile->second.v0, tile->second.u1, tile->second.v1},
                {icon.color.x, icon.color.y, icon.color.z, icon.alpha}, mode});
        }
        return quads;
    }

    QuadInstance QuadForScreen(const LandScreen& screen, float aspect)
    {
        const float w = aspect >= 1 ? ScreenSize : ScreenSize * aspect;
        const float h = aspect >= 1 ? ScreenSize / aspect : ScreenSize;
        return {{screen.x, screen.y + h / 2, screen.z}, {w / 2, 0, 0}, {0, h / 2, 0}, {0, 0, 1, 1}, {1, 1, 1, 1}, BillboardQuad};
    }

    std::vector<QuadInstance> QuadsForLabels(const std::vector<LandLabel>& labels, const std::vector<AtlasRect>& rects, int atlasWidth, int atlasHeight)
    {
        std::vector<QuadInstance> quads;
        for (size_t i = 0; i < labels.size() && i < rects.size(); ++i)
        {
            const LandLabel& label = labels[i];
            const AtlasRect& r = rects[i];
            const float w = label.height * static_cast<float>(r.w) / static_cast<float>(std::max(1, r.h));
            const float u0 = static_cast<float>(r.x) / static_cast<float>(atlasWidth), v0 = static_cast<float>(r.y) / static_cast<float>(atlasHeight);
            const float u1 = static_cast<float>(r.x + r.w) / static_cast<float>(atlasWidth);
            const float v1 = static_cast<float>(r.y + r.h) / static_cast<float>(atlasHeight);
            const float y = label.upright ? label.y : label.height / 2 + BillboardLift;
            quads.push_back({{label.x, y, label.z}, {w / 2, 0, 0}, {0, label.height / 2, 0}, {u0, v0, u1, v1},
                {label.color.x, label.color.y, label.color.z, label.alpha}, BillboardQuad});
        }
        return quads;
    }

    std::optional<LandPick> PickBox(const std::vector<LandBox>& boxes, const Ray& ray)
    {
        std::optional<LandPick> best;
        float bestT = 1e30f;
        for (const LandBox& box : boxes)
        {
            const float t = IntersectBox(ray, box.min, box.max);
            if (t >= 0 && t < bestT)
            {
                bestT = t;
                best = box.pick;
            }
        }
        return best;
    }

    void BuildPadBorder(const PadRect& pad, bool dark, LandGeometry& out, bool accent)
    {
        constexpr float AccentWidthFactor = 2.0f;
        constexpr float AccentHeightFactor = 1.5f;
        const Signals& signals = SignalsFor(dark);
        // A line of light around the pad.
        const Vec3 stone = accent ? signals.ok : signals.trace;
        const float glow = accent ? 0.9f : 0.75f;
        const float h = accent ? 0.06f * AccentHeightFactor : 0.06f;
        const float w = accent ? 0.12f * AccentWidthFactor : 0.12f;
        const float cx = (pad.minX + pad.maxX) / 2;
        const float cz = (pad.minZ + pad.maxZ) / 2;
        const float hw = (pad.maxX - pad.minX) / 2 + w;
        const float hd = (pad.maxZ - pad.minZ) / 2 + w;
        const size_t first = out.blocks.size();
        out.blocks.push_back(Lit(Block(cx, h / 2, pad.minZ - w / 2, hw * 2, h, w, stone), glow));
        out.blocks.push_back(Lit(Block(cx, h / 2, pad.maxZ + w / 2, hw * 2, h, w, stone), glow));
        out.blocks.push_back(Lit(Block(pad.minX - w / 2, h / 2, cz, w, h, hd * 2, stone), glow));
        out.blocks.push_back(Lit(Block(pad.maxX + w / 2, h / 2, cz, w, h, hd * 2, stone), glow));
        MarkPart(out, first);
    }
}
