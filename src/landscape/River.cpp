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
        constexpr float RiverGap = 21.5f;
        constexpr double StillRate = 32 * 1024;
        constexpr float LabelHeight = 0.28f;
        // Link posts, in front of the near bank.
        constexpr float LinkGap = 0.9f;
        constexpr float FirstLink = 5;
        constexpr float LinkStep = LinkPostStep;
        constexpr float PostHeight = 0.55f;
        constexpr float LampSize = 0.2f;
        constexpr float MaxLane = 3.5f;
        constexpr float LaneGap = 0.25f;
        // A channel wide enough for both lanes in flood, so the banks (and
        // the wall behind) stay put whatever the traffic.
        constexpr float Bed = 2 * MaxLane + LaneGap + 0.9f;
        // The rates' labels: this far past the far (upload) lane's water, whatever its width.
        constexpr float RateLabelWaterGap = 0.3f;
    }

    float LaneWidth(double rate)
    {
        return rate < StillRate ? 0.35f : std::min(MaxLane, 0.35f + 0.6f * static_cast<float>(std::log10(rate / StillRate)) + 0.25f);
    }

    float LaneSpeed(double rate)
    {
        return rate < StillRate ? 0 : 0.8f + 1.1f * static_cast<float>(std::log10(rate / 1024));
    }

    float RetransmitStrain(float retransmit)
    {
        return std::clamp((retransmit - 0.01f) / 0.09f, 0.0f, 1.0f);
    }

    std::string RateText(double rate)
    {
        return rate < StillRate ? "quiet" : FormatRate(rate);
    }

    float RiverFarEdge(const District& district)
    {
        const float zr = district.oz - RiverGap;
        return zr - Bed / 2;
    }

    float RiverNearEdge(const District& district)
    {
        const float zr = district.oz - RiverGap;
        return zr + Bed / 2;
    }

    float BuildRiver(const District& district, const RiverLanes& lanes, const SystemSnapshot& s, size_t hosts, bool dark, LandGeometry& out)
    {
        const Signals& signals = SignalsFor(dark);
        const float ox = district.ox;
        const float zr = district.oz - RiverGap;
        const float reach = std::max(70.0f, district.worldWidth / 2 + 40);
        out.flows.push_back(Flow(ox - reach, zr, ox + reach, zr, Bed, FlowKind::Mat, 0, 0, signals.haze, dark ? 0.35f : 0.5f));
        const float zDown = zr + LaneGap / 2 + lanes.downWidth / 2;
        const float zUp = zr - LaneGap / 2 - lanes.upWidth / 2;
        // Retransmissions muddy the water.
        const Vec3 down = Lerp(signals.down, signals.warn, lanes.strain), up = Lerp(signals.up, signals.warn, lanes.strain);
        out.flows.push_back(Flow(ox - reach, zDown, ox + reach, zDown, lanes.downWidth, FlowKind::Water, lanes.downSpeed, 0, down, 0.85f));
        // Upload flows the other way.
        out.flows.push_back(Flow(ox + reach, zUp, ox - reach, zUp, lanes.upWidth, FlowKind::Water, lanes.upSpeed, 0, up, 0.85f));
        uint64_t errors = 0, drops = 0;
        for (const NetLink& link : s.links)
        {
            errors += link.errors;
            drops += link.drops;
        }
        // Just past the far lane's water, following it as traffic widens it: the near
        // bank has the lamp posts, the devices and the Wi-Fi masts.
        const float labelZ = zUp - lanes.upWidth / 2 - RateLabelWaterGap;
        out.labels.push_back({"↓ " + RateText(s.rxRate), ox - 3, labelZ, LabelHeight, TextColorsFor(dark).down, 1});
        out.labels.push_back({"↑ " + RateText(s.txRate), ox + 3, labelZ, LabelHeight, TextColorsFor(dark).up, 1});
        out.boxes.push_back({{ox - reach, 0, zr - Bed / 2}, {ox + reach, 0.25f, zr + Bed / 2},
            {"Network",
                "↓ " + FormatRate(s.rxRate) + "  ↑ " + FormatRate(s.txRate) + "\n" + std::to_string(s.sockets.size()) + " connections to " +
                    std::to_string(hosts) + " hosts · " + std::to_string(s.listening.size()) + " listening ports\n" + "Retransmitting " +
                    Percent(s.retransmit) + " · " + std::to_string(errors) + " errors, " + std::to_string(drops) + " drops in the last second",
                {ox, 0.25f, zr}}});
        return RiverFarEdge(district);
    }

    float LinkPostX(const District& district, size_t slot)
    {
        return district.ox + FirstLink + static_cast<float>(slot) * LinkStep;
    }

    float LinkPostZ(const District& district)
    {
        return district.oz - RiverGap + Bed / 2 + LinkGap;
    }

    void BuildLinks(const District& district, const std::vector<std::string>& slots, const std::vector<NetLink>& links, bool dark,
        LandGeometry& out)
    {
        const Palette& palette = PaletteFor(dark);
        const Signals& signals = SignalsFor(dark);
        const float z = LinkPostZ(district);
        for (size_t slot = 0; slot < slots.size(); ++slot)
        {
            const auto link = std::find_if(links.begin(), links.end(), [&](const NetLink& l) { return l.name == slots[slot]; });
            if (slots[slot].empty() || link == links.end())
            {
                continue;
            }
            const float x = LinkPostX(district, slot);
            const Vec3 lamp = !link->up ? signals.stone : link->vpn ? signals.up : signals.ok;
            out.blocks.push_back(Block(x, 0, z, 0.08f, PostHeight, 0.08f, signals.stone));
            out.blocks.push_back(Lit(Block(x, PostHeight, z, LampSize, LampSize, LampSize, lamp), link->up ? 0.9f : 0));
            out.labels.push_back({link->name, x, z + 0.4f, 0.16f, palette.subtext, 1});
            const float top = PostHeight + LampSize;
            out.boxes.push_back({{x - LampSize, 0, z - LampSize}, {x + LampSize, top, z + LampSize},
                {link->name,
                    std::string(link->up ? "Up" : "Down") + (link->vpn ? " · VPN" : "") + "\n" + std::to_string(link->errors) + " errors, " +
                        std::to_string(link->drops) + " drops in the last second",
                    {x, top, z}}});
        }
    }
}
