#include "River.h"

#include "Format.h"
#include "Theme.h"

#include <algorithm>
#include <cmath>

namespace Gibson
{
    namespace
    {
        // Distance back (-z) from the obelisk.
        constexpr float RiverGap = 10.5f;
        constexpr double StillRate = 32 * 1024;
        constexpr float LabelHeight = 0.28f;
    }

    float LaneWidth(double rate)
    {
        return rate < StillRate ? 0.35f : std::min(3.5f, 0.35f + 0.6f * static_cast<float>(std::log10(rate / StillRate)) + 0.25f);
    }

    float LaneSpeed(double rate)
    {
        return rate < StillRate ? 0 : 0.8f + 1.1f * static_cast<float>(std::log10(rate / 1024));
    }

    std::string RateText(double rate)
    {
        return rate < StillRate ? "quiet" : FormatRate(rate);
    }

    float BuildRiver(const District& district, const RiverLanes& lanes, const SystemSnapshot& s, size_t hosts, bool dark, LandGeometry& out)
    {
        const Signals& signals = SignalsFor(dark);
        const float ox = district.ox;
        const float zr = district.oz - RiverGap;
        const float reach = std::max(70.0f, district.worldWidth / 2 + 40);
        const float gap = 0.25f;
        const float bed = lanes.downWidth + lanes.upWidth + gap + 0.9f;
        out.flows.push_back(Flow(ox - reach, zr, ox + reach, zr, bed, FlowKind::Trace, 0, 0, signals.haze, dark ? 0.35f : 0.5f));
        const float zDown = zr + gap / 2 + lanes.downWidth / 2;
        const float zUp = zr - gap / 2 - lanes.upWidth / 2;
        out.flows.push_back(Flow(ox - reach, zDown, ox + reach, zDown, lanes.downWidth, FlowKind::Water, lanes.downSpeed, 0, signals.down, 0.85f));
        // Upload flows the other way.
        out.flows.push_back(Flow(ox + reach, zUp, ox - reach, zUp, lanes.upWidth, FlowKind::Water, lanes.upSpeed, 0, signals.up, 0.85f));
        out.labels.push_back({"↓ " + RateText(s.rxRate), ox - 3, zr + bed / 2 + 0.45f, LabelHeight, signals.down, 1});
        out.labels.push_back({"↑ " + RateText(s.txRate), ox + 3, zr + bed / 2 + 0.45f, LabelHeight, signals.up, 1});
        out.boxes.push_back({{ox - reach, 0, zr - bed / 2}, {ox + reach, 0.25f, zr + bed / 2},
            {"Network",
                "↓ " + FormatRate(s.rxRate) + "  ↑ " + FormatRate(s.txRate) + "\n" + std::to_string(s.sockets.size()) + " connections to " +
                    std::to_string(hosts) + " hosts · " + std::to_string(s.listening.size()) + " listening ports",
                {ox, 0.25f, zr}}});
        return zr - bed / 2;
    }
}
