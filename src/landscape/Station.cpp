#include "Station.h"

#include "Format.h"
#include "River.h"

#include <glib.h>

#include <algorithm>
#include <cmath>

namespace Gibson
{
    namespace
    {
        constexpr float TierStep = 0.24f;
        constexpr float TierLighten = 0.06f;
        constexpr float FillFloor = 0.06f;
        constexpr float FillTrim = 0.2f;
        constexpr float TankBack = 0.05f;
        constexpr float TankRail = 0.06f;
        constexpr float TankCap = 0.06f;
        constexpr float TankFoot = 0.05f;
        // The fill stops this short of the frame's front edge, so it never touches it.
        constexpr float TankFrontPad = 0.06f;
        constexpr float FillGlowFloor = 0.05f;
        constexpr float FillGlowSpan = 0.3f;
        constexpr float BackPanelShade = 0.75f;
        constexpr float FrameLighten = 0.12f;
        constexpr float WarmFrom = 0.7f;
        constexpr float WarmSpan = 0.25f;
        constexpr float VideoWarmFrom = 0.5f;
        constexpr float VideoWarmSpan = 0.45f;

        constexpr float LocalPadDepth = 4.8f;
        // The CPU stands a little toward the back, and the tanks well behind it, leaving the front
        // strip of the pad for the labels, the ports and the browser terminals.
        constexpr float LocalPieceZ = -0.35f;
        constexpr float LocalTankZ = -1.7f;
        // Every tank a column of its own, the nearest clear of the outer core ring.
        constexpr float LocalColumnX = 2.35f;
        constexpr float LocalColumnStep = 1.0f;
        constexpr float LocalPadMargin = 0.6f;
        constexpr size_t MaxDiskLabelChars = 8;
        // Wide enough for three disk tanks clear of the pyramid, of each other and of the pad edge.
        constexpr float IslandPadWidth = 6.8f;
        // Kept between neighbouring islands so the pads do not meet.
        constexpr float IslandPadGap = 1.0f;
        constexpr float IslandStep = IslandPadWidth + IslandPadGap;
        constexpr float IslandPadDepth = 4.4f;
        constexpr float PadHeight = 0.16f;
        constexpr float PadLighten = 0.06f;
        constexpr float PieceZ = -0.5f;
        constexpr float TankZ = -1.55f;
        constexpr float MemoryX = -1.7f;
        constexpr float VideoX = -2.7f;
        constexpr float SwapGap = 1.1f;
        // Past the pyramid, and wider than a tank, so the row does not overlap.
        constexpr float DiskX = 1.2f;
        constexpr float DiskStep = 1.0f;
        constexpr float BaseTankWidth = 0.85f;
        constexpr float BaseTankHeight = 1.8f;
        constexpr float BaseTankDepth = 0.45f;
        constexpr float BaseTankInset = 0.15f;
        constexpr float MemoryPressureFloor = 0.15f;
        constexpr float MemoryPressureSpan = 0.85f;
        constexpr size_t MaxIslandDisks = 3;

        // The reach of `columns` tanks beside the CPU, at least the narrowest pad.
        float ReachOf(size_t columns)
        {
            return columns == 0 ? StationMinHalfWidth
                                : std::max(StationMinHalfWidth, LocalColumnX + static_cast<float>(columns - 1) * LocalColumnStep + BaseTankWidth / 2 + LocalPadMargin);
        }

        StationScale MakeScale(float size, float padWidth, float padDepth, float pieceZ, float tankZ, size_t maxDisks, float memoryX, float videoX, float swapGap, float diskX, float diskStep)
        {
            return {size,
                padWidth,
                padDepth,
                PadHeight,
                PadLighten,
                pieceZ,
                tankZ,
                memoryX * size,
                videoX * size,
                swapGap * size,
                diskX * size,
                diskStep * size,
                BaseTankWidth * size,
                BaseTankHeight * size,
                BaseTankDepth * size,
                BaseTankInset * size,
                MemoryPressureFloor,
                MemoryPressureSpan,
                maxDisks};
        }
    }

    StationScale LocalScale()
    {
        return MakeScale(1.0f, 2 * StationMinHalfWidth, LocalPadDepth, LocalPieceZ, LocalTankZ, 64, -LocalColumnX, LocalVideoX(false), -LocalColumnStep, LocalColumnX, LocalColumnStep);
    }

    StationScale IslandScale()
    {
        return MakeScale(0.8f, IslandPadWidth, IslandPadDepth, PieceZ, TankZ, MaxIslandDisks, MemoryX, VideoX, SwapGap, DiskX, DiskStep);
    }

    float PeerIslandBackGap()
    {
        return 4.5f;
    }

    Vec3 LocalStationCenter(const District& district)
    {
        return {district.ox, 0, district.oz};
    }

    void FitStation(District& district, const SystemSnapshot& snapshot)
    {
        // Memory, then swap and video outward on the left; the disks on the right.
        district.padLeft = ReachOf(1 + (snapshot.swapTotal > 0 ? 1 : 0) + snapshot.gpus.size());
        district.padRight = ReachOf(snapshot.disks.size());
    }

    float LocalVideoX(bool hasSwap, size_t gpu)
    {
        return -LocalColumnX - LocalColumnStep * ((hasSwap ? 2.0f : 1.0f) + static_cast<float>(gpu));
    }

    std::string VideoTitle(const std::vector<VideoMemory>& gpus, size_t gpu)
    {
        const std::string& name = gpus[gpu].name;
        if (name.empty())
        {
            return gpus.size() > 1 ? "Video " + std::to_string(gpu + 1) : std::string("Video");
        }
        // Two of the same card: told apart by their place.
        size_t same = 0;
        size_t place = 0;
        for (size_t i = 0; i < gpus.size(); ++i)
        {
            if (gpus[i].name == name)
            {
                ++same;
                place = i <= gpu ? same : place;
            }
        }
        return same > 1 ? name + " (" + std::to_string(place) + ")" : name;
    }

    std::string VideoDetail(const VideoMemory& gpu)
    {
        return FormatSize(gpu.used) + " of " + FormatSize(gpu.total) + (gpu.shared ? " shared memory (half the RAM)" : "");
    }

    std::string DiskLabelName(const std::string& path)
    {
        const size_t slash = path.find_last_not_of('/') == std::string::npos ? std::string::npos : path.rfind('/', path.find_last_not_of('/'));
        std::string name = slash == std::string::npos ? path : path.substr(slash + 1);
        while (name.size() > 1 && name.back() == '/')
        {
            name.pop_back();
        }
        if (!g_utf8_validate(name.c_str(), -1, nullptr) || g_utf8_strlen(name.c_str(), -1) <= static_cast<glong>(MaxDiskLabelChars))
        {
            return name;
        }
        g_autofree char* start = g_utf8_substring(name.c_str(), 0, MaxDiskLabelChars - 1);
        return std::string(start) + "…";
    }

    LandLabel PadLabel(std::string text, float x, float z, float height, Vec3 color, float alpha)
    {
        return {std::move(text), x, z, height, color, alpha, true, PadHeight + height / 2 + BillboardLift};
    }

    Vec3 IslandCenter(const District& district, size_t slot, size_t maxSlots)
    {
        const float back = RiverNearEdge(district) + PeerIslandBackGap();
        const StationScale scale = IslandScale();
        return {district.ox + (static_cast<float>(slot) - static_cast<float>(maxSlots - 1) / 2.0f) * IslandStep, 0,
            back + scale.padDepth / 2};
    }

    float StationFrontEdge(Vec3 padCenter, float padDepth)
    {
        return padCenter.z + padDepth / 2;
    }

    float BuildPyramid(float x, float baseY, float z, float scale, Vec3 glow, LandGeometry& out, float emissive)
    {
        for (int tier = 0; tier < PyramidTiers; ++tier)
        {
            const float width = (PyramidBaseWidth - static_cast<float>(tier) * TierStep) * scale;
            out.blocks.push_back(Lit(Block(x, baseY + static_cast<float>(tier) * PyramidTierHeight * scale, z, width, PyramidTierHeight * scale, width,
                Lighten(glow, TierLighten * static_cast<float>(tier))), emissive));
        }
        return baseY + static_cast<float>(PyramidTiers) * PyramidTierHeight * scale;
    }

    void BuildTank(Vec3 at, float width, float height, float depth, float inset, float fill, Vec3 frame, Vec3 color, LandGeometry& out)
    {
        // A back panel and the fill first; then the open frame around them,
        // so the fill reads as a column of its own and not as paint on a slab.
        const float back = at.z - depth / 2 + TankBack / 2;
        out.blocks.push_back(Block(at.x, at.y, back, width - TankRail, height, TankBack, frame * BackPanelShade));
        const float fillDepth = depth - TankBack - TankFrontPad;
        const float fillZ = at.z - depth / 2 + TankBack + fillDepth / 2;
        out.blocks.push_back(Lit(Block(at.x, at.y + TankFoot, fillZ, width - inset, FillFloor + (height - TankFoot - FillTrim) * fill, fillDepth, color), FillGlowFloor + FillGlowSpan * fill));
        const Vec3 metal = Lighten(frame, FrameLighten);
        out.blocks.push_back(Block(at.x, at.y, at.z, width, TankFoot, depth, metal));
        out.blocks.push_back(Block(at.x, at.y + height, at.z, width, TankCap, depth, metal));
        out.blocks.push_back(Block(at.x - width / 2 + TankRail / 2, at.y, at.z - depth / 2 + TankRail / 2, TankRail, height, TankRail, metal));
        out.blocks.push_back(Block(at.x + width / 2 - TankRail / 2, at.y, at.z - depth / 2 + TankRail / 2, TankRail, height, TankRail, metal));
    }

    Vec3 DiskColor(const Signals& signals, float fill, float io)
    {
        return Lighten(Lerp(signals.trace, signals.hot, std::clamp((fill - WarmFrom) / WarmSpan, 0.0f, 1.0f)), io);
    }

    Vec3 VideoFillColor(const Signals& signals, float fill)
    {
        return Lerp(signals.down, signals.hot, std::clamp((fill - VideoWarmFrom) / VideoWarmSpan, 0.0f, 1.0f));
    }

    PadRim PadRimFor(const Signals& signals, bool lit, float strain)
    {
        constexpr float NeonGlow = 0.8f;
        constexpr float AwayTrace = 0.25f;
        if (!lit)
        {
            return {Lerp(signals.stone, signals.trace, AwayTrace), 0};
        }
        // Through `up` rather than straight across: the trace color and hot
        // face each other on the color wheel, and halfway between them is grey.
        const float s = std::clamp(strain, 0.0f, 1.0f);
        const Vec3 color = s < 0.5f ? Lerp(signals.trace, signals.up, s * 2) : Lerp(signals.up, signals.hot, s * 2 - 1);
        return {color, NeonGlow};
    }

    void BuildStationPad(float x, float z, const StationScale& scale, PadRim rim, LandGeometry& out)
    {
        out.blocks.push_back(Lit(Block(x, 0, z, scale.padWidth, scale.padHeight, scale.padDepth, rim.color), rim.glow));
        out.pads.push_back({x - scale.padWidth / 2, x + scale.padWidth / 2, z - scale.padDepth / 2, z + scale.padDepth / 2, scale.padHeight});
    }

    void BuildStationDisks(float rowX, float rowZ, float baseY, const StationScale& scale, Vec3 frame, const Signals& signals,
        const std::vector<StationDisk>& disks, LandGeometry& out, const std::string& target)
    {
        for (size_t i = 0; i < disks.size(); ++i)
        {
            const StationDisk& disk = disks[i];
            const float dx = rowX + static_cast<float>(i) * scale.diskStep;
            const Vec3 at = {dx, baseY, rowZ};
            BuildTank(at, scale.tankWidth, scale.tankHeight, scale.tankDepth, scale.tankInset, disk.fill, frame,
                DiskColor(signals, disk.fill, disk.io), out);
            if (!disk.hoverTitle.empty())
            {
                const Vec3 anchor = disk.pickAnchor.x == 0 && disk.pickAnchor.y == 0 && disk.pickAnchor.z == 0
                    ? Vec3{dx, baseY + scale.tankHeight, rowZ}
                    : disk.pickAnchor;
                out.boxes.push_back({{dx - scale.tankWidth / 2, baseY, rowZ - scale.tankDepth / 2},
                    {dx + scale.tankWidth / 2, baseY + scale.tankHeight, rowZ + scale.tankDepth / 2 + 0.1f},
                    {disk.hoverTitle, disk.hoverDetail, anchor, 0, target}});
            }
            if (!disk.label.empty())
            {
                const Vec3 color = disk.labelColor.x == 0 && disk.labelColor.y == 0 && disk.labelColor.z == 0 ? signals.trace : disk.labelColor;
                out.labels.push_back(PadLabel(disk.label, dx, rowZ + scale.tankDepth / 2 + TankLabelGap, TankLabelHeight, color, disk.labelAlpha));
            }
        }
    }

    void BuildPadDeck(float x, float z, float width, float depth, const StationScale& scale, const Signals& signals, LandGeometry& out)
    {
        constexpr float DeckHeight = 0.02f;
        constexpr float DeckInset = 0.08f;
        out.blocks.push_back(Block(x, scale.padHeight - DeckHeight, z, width - 2 * DeckInset, DeckHeight + 0.001f, depth - 2 * DeckInset,
            Lighten(signals.stone, scale.padLighten)));
    }

    float AddPrismModel(LandGeometry& out, const std::shared_ptr<const ModelMesh>& model, float x, float apexY, float z, float size, bool lit)
    {
        // Unlit, it greys as the prism does.
        constexpr float Unlit = 0.5f;
        if (!model || model->size.y <= 0)
        {
            return apexY;
        }
        const float scale = std::min(PrismModelHeight * size / model->size.y, PrismModelWidth * size / std::max({model->size.x, model->size.z, 1e-3f}));
        const float tint = lit ? 1.0f : Unlit;
        AddModelInstance(out, model, {{x, apexY, z}, scale, {tint, tint, tint}, 0});
        return apexY + scale * model->size.y;
    }

    float BuildStationCore(float x, float z, const StationScale& scale, bool lit, PadRim pad, float cpuLoad, float memoryFill, float swapFill,
        const Signals& signals, LandGeometry& out, std::vector<LandBox>* boxes, const std::string& namePrefix, const std::string& target,
        const std::string& cpuDetail, const std::string& memoryDetail, const std::string& swapDetail, const std::shared_ptr<const ModelMesh>& prismModel)
    {
        BuildStationPad(x, z, scale, pad, out);
        const float pz = z + scale.pieceZ;
        const Vec3 cpuGlow = lit ? LoadColor(signals, cpuLoad) : signals.stone;
        const float top = BuildPyramid(x, scale.padHeight, pz, scale.size, cpuGlow, out, lit ? 0.15f + 0.35f * cpuLoad : 0);
        // The CPU's hover box reaches through the model on it.
        const float crown = AddPrismModel(out, prismModel, x, top, pz, scale.size, lit);
        const float half = PyramidBaseWidth * scale.size / 2;
        if (boxes != nullptr && !namePrefix.empty())
        {
            boxes->push_back({{x - half, scale.padHeight, pz - half}, {x + half, crown, pz + half},
                {namePrefix + " · CPU", cpuDetail, {x, crown, pz}, 0, target}});
        }

        const float tz = z + scale.tankZ;
        const float mx = x + scale.memoryX;
        const Vec3 memoryColor =
            lit ? Pressure(signals.trace, signals, (memoryFill - scale.memoryPressureFloor) / scale.memoryPressureSpan) : signals.stone;
        BuildTank({mx, scale.padHeight, tz}, scale.tankWidth, scale.tankHeight, scale.tankDepth, scale.tankInset, memoryFill, signals.stone,
            memoryColor, out);
        if (boxes != nullptr && !namePrefix.empty())
        {
            boxes->push_back({{mx - scale.tankWidth / 2, scale.padHeight, tz - scale.tankDepth / 2},
                {mx + scale.tankWidth / 2, scale.padHeight + scale.tankHeight, tz + scale.tankDepth / 2},
                {namePrefix + " · Memory", memoryDetail, {mx, scale.padHeight + scale.tankHeight, tz}, 0, target}});
        }

        if (swapFill >= 0)
        {
            const float sx = mx + scale.swapGapX;
            BuildTank({sx, scale.padHeight, tz}, scale.tankWidth, scale.tankHeight, scale.tankDepth, scale.tankInset, swapFill, signals.stone,
                Pressure(signals.trace, signals, (swapFill - scale.memoryPressureFloor) / scale.memoryPressureSpan), out);
            if (boxes != nullptr && !namePrefix.empty())
            {
                boxes->push_back({{sx - scale.tankWidth / 2, scale.padHeight, tz - scale.tankDepth / 2},
                    {sx + scale.tankWidth / 2, scale.padHeight + scale.tankHeight, tz + scale.tankDepth / 2},
                    {namePrefix + " · Swap", swapDetail, {sx, scale.padHeight + scale.tankHeight, tz}, 0, target}});
            }
        }
        return top;
    }

    void BuildStationVideo(float x, float z, const StationScale& scale, bool lit, float vramFill, const Signals& signals, LandGeometry& out,
        std::vector<LandBox>* boxes, const std::string& namePrefix, const std::string& target, const std::string& detail, size_t gpu,
        const std::string& title)
    {
        const float tz = z + scale.tankZ;
        const float vx = x + scale.videoX - static_cast<float>(gpu) * scale.diskStep;
        const Vec3 color = lit ? VideoFillColor(signals, vramFill) : signals.stone;
        BuildTank({vx, scale.padHeight, tz}, scale.tankWidth, scale.tankHeight, scale.tankDepth, scale.tankInset, vramFill, signals.stone, color,
            out);
        if (boxes != nullptr && !namePrefix.empty())
        {
            boxes->push_back({{vx - scale.tankWidth / 2, scale.padHeight, tz - scale.tankDepth / 2},
                {vx + scale.tankWidth / 2, scale.padHeight + scale.tankHeight, tz + scale.tankDepth / 2},
                {namePrefix + " · " + title, detail, {vx, scale.padHeight + scale.tankHeight, tz}, 0, target}});
        }
    }
}
