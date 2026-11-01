#include "Station.h"

#include "Format.h"
#include "River.h"

#include <algorithm>

namespace Gibson
{
    namespace
    {
        constexpr float TierStep = 0.24f;
        constexpr float TierLighten = 0.06f;
        constexpr float FillFloor = 0.06f;
        constexpr float FillTrim = 0.2f;
        constexpr float FillFront = 0.06f;
        constexpr float FillBulge = 0.05f;
        constexpr float WarmFrom = 0.7f;
        constexpr float WarmSpan = 0.25f;
        constexpr float VideoWarmFrom = 0.5f;
        constexpr float VideoWarmSpan = 0.45f;

        constexpr float IslandStep = 6.0f;
        constexpr float LocalPadWidth = 12.0f;
        constexpr float LocalPadDepth = 5.5f;
        constexpr float IslandPadWidth = 5.0f;
        constexpr float IslandPadDepth = 4.4f;
        constexpr float PadHeight = 0.1f;
        constexpr float PadLighten = 0.06f;
        constexpr float PieceZ = -0.5f;
        constexpr float MemoryX = -1.7f;
        constexpr float VideoX = -2.7f;
        constexpr float SwapGap = 1.1f;
        constexpr float DiskX = 1.3f;
        constexpr float DiskStep = 0.6f;
        constexpr float BaseTankWidth = 0.85f;
        constexpr float BaseTankHeight = 2.2f;
        constexpr float BaseTankDepth = 0.3f;
        constexpr float BaseTankInset = 0.15f;
        constexpr float MemoryPressureFloor = 0.15f;
        constexpr float MemoryPressureSpan = 0.85f;
        constexpr size_t MaxIslandDisks = 3;

        StationScale MakeScale(float size, float padWidth, float padDepth, size_t maxDisks)
        {
            return {size,
                padWidth,
                padDepth,
                PadHeight,
                PadLighten,
                PieceZ,
                MemoryX * size,
                VideoX * size,
                SwapGap * size,
                DiskX * size,
                DiskStep * size,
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
        return MakeScale(1.0f, LocalPadWidth, LocalPadDepth, 64);
    }

    StationScale IslandScale()
    {
        return MakeScale(0.8f, IslandPadWidth, IslandPadDepth, MaxIslandDisks);
    }

    float PeerIslandBackGap()
    {
        return 4.5f;
    }

    Vec3 LocalStationCenter(const District& district)
    {
        return {district.ox, 0, district.oz};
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
        out.blocks.push_back(Block(at.x, at.y, at.z, width, height, depth, frame));
        out.blocks.push_back(Block(at.x, at.y, at.z + FillFront, width - inset, FillFloor + (height - FillTrim) * fill, depth + FillBulge, color));
    }

    Vec3 DiskColor(const Signals& signals, float fill, float io)
    {
        return Lighten(Lerp(signals.trace, signals.hot, std::clamp((fill - WarmFrom) / WarmSpan, 0.0f, 1.0f)), io);
    }

    Vec3 VideoFillColor(const Signals& signals, float fill)
    {
        return Lerp(signals.down, signals.hot, std::clamp((fill - VideoWarmFrom) / VideoWarmSpan, 0.0f, 1.0f));
    }

    void BuildStationPad(float x, float z, const StationScale& scale, Vec3 color, LandGeometry& out)
    {
        out.blocks.push_back(Block(x, 0, z, scale.padWidth, scale.padHeight, scale.padDepth, color));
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
                out.labels.push_back({disk.label, dx, rowZ + scale.tankDepth / 2 + 0.55f, 0.28f, color, disk.labelAlpha});
            }
        }
    }

    float BuildStationCore(float x, float z, const StationScale& scale, bool lit, Vec3 padColor, float cpuLoad, float memoryFill, float swapFill,
        const Signals& signals, LandGeometry& out, std::vector<LandBox>* boxes, const std::string& namePrefix, const std::string& target,
        const std::string& cpuDetail, const std::string& memoryDetail, const std::string& swapDetail)
    {
        BuildStationPad(x, z, scale, padColor, out);
        const float pz = z + scale.pieceZ;
        const Vec3 cpuGlow = lit ? LoadColor(signals, cpuLoad) : signals.stone;
        const float top = BuildPyramid(x, scale.padHeight, pz, scale.size, cpuGlow, out, lit ? 0.15f + 0.35f * cpuLoad : 0);
        const float half = PyramidBaseWidth * scale.size / 2;
        if (boxes != nullptr && !namePrefix.empty())
        {
            boxes->push_back({{x - half, scale.padHeight, pz - half}, {x + half, top, pz + half},
                {namePrefix + " · CPU", cpuDetail, {x, top, pz}, 0, target}});
        }

        const float mx = x + scale.memoryX;
        const Vec3 memoryColor =
            lit ? Pressure(signals.trace, signals, (memoryFill - scale.memoryPressureFloor) / scale.memoryPressureSpan) : signals.stone;
        BuildTank({mx, scale.padHeight, pz}, scale.tankWidth, scale.tankHeight, scale.tankDepth, scale.tankInset, memoryFill, signals.stone,
            memoryColor, out);
        if (boxes != nullptr && !namePrefix.empty())
        {
            boxes->push_back({{mx - scale.tankWidth / 2, scale.padHeight, pz - scale.tankDepth / 2},
                {mx + scale.tankWidth / 2, scale.padHeight + scale.tankHeight, pz + scale.tankDepth / 2},
                {namePrefix + " · Memory", memoryDetail, {mx, scale.padHeight + scale.tankHeight, pz}, 0, target}});
        }

        if (swapFill >= 0)
        {
            const float sx = mx + scale.swapGapX;
            BuildTank({sx, scale.padHeight, pz}, scale.tankWidth, scale.tankHeight, scale.tankDepth, scale.tankInset, swapFill, signals.stone,
                Pressure(signals.trace, signals, (swapFill - scale.memoryPressureFloor) / scale.memoryPressureSpan), out);
            if (boxes != nullptr && !namePrefix.empty())
            {
                boxes->push_back({{sx - scale.tankWidth / 2, scale.padHeight, pz - scale.tankDepth / 2},
                    {sx + scale.tankWidth / 2, scale.padHeight + scale.tankHeight, pz + scale.tankDepth / 2},
                    {namePrefix + " · Swap", swapDetail, {sx, scale.padHeight + scale.tankHeight, pz}, 0, target}});
            }
        }
        return top;
    }

    void BuildStationVideo(float x, float z, const StationScale& scale, bool lit, float vramFill, const Signals& signals, LandGeometry& out,
        std::vector<LandBox>* boxes, const std::string& namePrefix, const std::string& target, const std::string& detail)
    {
        const float pz = z + scale.pieceZ;
        const float vx = x + scale.videoX;
        const Vec3 color = lit ? VideoFillColor(signals, vramFill) : signals.stone;
        BuildTank({vx, scale.padHeight, pz}, scale.tankWidth, scale.tankHeight, scale.tankDepth, scale.tankInset, vramFill, signals.stone, color,
            out);
        if (boxes != nullptr && !namePrefix.empty())
        {
            boxes->push_back({{vx - scale.tankWidth / 2, scale.padHeight, pz - scale.tankDepth / 2},
                {vx + scale.tankWidth / 2, scale.padHeight + scale.tankHeight, pz + scale.tankDepth / 2},
                {namePrefix + " · Video", detail, {vx, scale.padHeight + scale.tankHeight, pz}, 0, target}});
        }
    }
}
