#include "Station.h"

#include <algorithm>

namespace Gibson
{
    namespace
    {
        constexpr float TierStep = 0.27f;
        constexpr float TierLighten = 0.06f;
        constexpr float FillFloor = 0.06f;
        constexpr float FillTrim = 0.2f;
        constexpr float FillFront = 0.06f;
        constexpr float FillBulge = 0.05f;
        constexpr float WarmFrom = 0.7f;
        constexpr float WarmSpan = 0.25f;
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
        out.blocks.push_back(Block(at.x, 0, at.z, width, height, depth, frame));
        out.blocks.push_back(Block(at.x, 0, at.z + FillFront, width - inset, FillFloor + (height - FillTrim) * fill, depth + FillBulge, color));
    }

    Vec3 DiskColor(const Signals& signals, float fill, float io)
    {
        return Lighten(Lerp(signals.trace, signals.hot, std::clamp((fill - WarmFrom) / WarmSpan, 0.0f, 1.0f)), io);
    }
}
