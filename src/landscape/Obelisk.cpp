#include "Obelisk.h"

#include "Format.h"
#include "Theme.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace Gibson
{
    namespace
    {
        constexpr float PlinthWidth = 3.4f;
        constexpr float PlinthHeight = 0.2f;
        // The stepped pyramid on the plinth.
        constexpr int Tiers = 4;
        constexpr float BaseWidth = 1.15f;
        constexpr float TierStep = 0.27f;
        constexpr float TierHeight = 0.42f;
        constexpr float CoreRing = 1.25f;
        // Many cores stand on two rings instead.
        constexpr size_t OneRingCores = 16;
        constexpr float InnerRing = 1.0f;
        constexpr float OuterRing = 1.5f;
        constexpr float CoreBase = 0.35f;
        constexpr float CoreRise = 1.6f;
        constexpr float LabelHeight = 0.28f;
        constexpr float LabelGap = 3.6f;

        constexpr float SocketRing = 3;
        constexpr float PostHeight = 0.2f;
        constexpr float PostWidth = 0.06f;
        constexpr float PlateWidth = 0.48f;
        constexpr float PlateHeight = 0.3f;
        constexpr float PlateDepth = 0.06f;
        constexpr float NumberHeight = 0.13f;
        // The pyramid's heat runs from cool to hot over this range (°C).
        constexpr double CoolTemp = 45;
        constexpr double HotTemp = 95;

        // Where slot `slot` stands among the arc's places, numbered left to
        // right: the first slots take the middle, then alternate outward.
        size_t ArcPlace(size_t slot)
        {
            const size_t middle = MaxListening / 2;
            const size_t step = (slot + 1) / 2;
            return slot % 2 == 1 ? middle - step : middle + step;
        }
    }

    float HeatOf(double celsius)
    {
        return std::clamp(static_cast<float>((celsius - CoolTemp) / (HotTemp - CoolTemp)), 0.0f, 1.0f);
    }

    void BuildObelisk(const District& district, const ObeliskState& state, const SystemSnapshot& s, bool dark, LandGeometry& out)
    {
        const Palette& palette = PaletteFor(dark);
        const Signals& signals = SignalsFor(dark);
        const float ox = district.ox, oz = district.oz;
        const std::vector<float>& cores = state.cores;
        // CPU stalls redden the plinth; the pyramid glows with the package's
        // heat (with the load when there is no sensor), a little lighter
        // toward the top so the steps read.
        out.blocks.push_back(Block(ox, 0, oz, PlinthWidth, PlinthHeight, PlinthWidth, Pressure(signals.stone, signals, state.stall)));
        const Vec3 glow = state.celsius > 0 ? LoadColor(signals, HeatOf(state.celsius)) : LoadColor(signals, state.cpu);
        for (int tier = 0; tier < Tiers; ++tier)
        {
            const float width = BaseWidth - static_cast<float>(tier) * TierStep;
            out.blocks.push_back(Block(ox, PlinthHeight + static_cast<float>(tier) * TierHeight, oz, width, TierHeight, width,
                Lighten(glow, 0.06f * static_cast<float>(tier))));
        }
        const float top = PlinthHeight + Tiers * TierHeight;

        // A pillar per core around the pyramid, the first one in front and
        // the rest going round clockwise as seen from above.
        const size_t count = cores.size();
        const bool twoRings = count > OneRingCores;
        for (size_t i = 0; i < count; ++i)
        {
            const float radius = twoRings ? (i % 2 == 0 ? OuterRing : InnerRing) : CoreRing;
            const float angle = Pi / 2 - 2 * Pi * static_cast<float>(i) / static_cast<float>(count);
            const float width = std::min(0.3f, 2 * Pi * radius / static_cast<float>(twoRings ? (count + 1) / 2 : count) * 0.55f);
            const float height = CoreBase + cores[i] * CoreRise;
            const float x = ox + std::cos(angle) * radius, z = oz + std::sin(angle) * radius;
            out.blocks.push_back(Block(x, PlinthHeight, z, width, height, width, LoadColor(signals, cores[i])));
            const float busy = i < s.cores.size() ? s.cores[i] : cores[i];
            out.boxes.push_back({{x - width / 2, PlinthHeight, z - width / 2}, {x + width / 2, PlinthHeight + height, z + width / 2},
                {"Core " + std::to_string(i), Percent(busy) + " busy", {x, PlinthHeight + height, z}}});
        }

        // Throttling: a red dashed ring around the plinth.
        const float half = PlinthWidth / 2;
        if (state.throttling)
        {
            const float r = half + 0.2f;
            const float corners[5][2] = {{-r, -r}, {r, -r}, {r, r}, {-r, r}, {-r, -r}};
            for (int i = 0; i < 4; ++i)
            {
                out.flows.push_back(Flow(ox + corners[i][0], oz + corners[i][1], ox + corners[i + 1][0], oz + corners[i + 1][1], 0.09f, FlowKind::Dashes,
                    0, 0, signals.alert, 0.95f));
            }
        }

        float peak = 0;
        for (float core : s.cores)
        {
            peak = std::max(peak, core);
        }
        out.labels.push_back({"CPU " + Percent(state.cpu) + (state.celsius > 0 ? "  ·  " + std::to_string(state.celsius) + " °C" : ""), ox,
            oz + LabelGap, LabelHeight, palette.subtext, 1});
        std::string detail = Percent(s.cpu) + " busy over " + std::to_string(s.cores.size()) + " cores, busiest " + Percent(peak) + "\n" +
            "Stalled waiting for CPU " + std::to_string(static_cast<int>(s.cpuPressure)) + "% of the time";
        if (s.packageTemp > 0)
        {
            detail += "\n" + std::to_string(static_cast<int>(std::lround(s.packageTemp))) + " °C" + (s.throttling ? ", throttling" : "");
        }
        out.boxes.push_back({{ox - BaseWidth / 2, 0, oz - BaseWidth / 2}, {ox + BaseWidth / 2, top, oz + BaseWidth / 2}, {"CPU", detail, {ox, top, oz}}});
        out.boxes.push_back({{ox - half, 0, oz - half}, {ox + half, PlinthHeight, oz + half}, {"CPU", detail, {ox, top, oz}}});
    }

    void BuildSockets(const District& district, const std::vector<std::string>& slots, const std::set<std::string>& exposed, bool dark,
        LandGeometry& out)
    {
        const Signals& signals = SignalsFor(dark);
        for (size_t slot = 0; slot < std::min(slots.size(), MaxListening); ++slot)
        {
            const std::string& port = slots[slot];
            if (port.empty())
            {
                continue;
            }
            // Facing the world: an arc across the front of the obelisk.
            const float along = static_cast<float>(ArcPlace(slot)) / static_cast<float>(MaxListening - 1);
            const float angle = Pi * (0.06f + 0.88f * along);
            const float px = district.ox + std::cos(angle) * SocketRing, pz = district.oz + std::sin(angle) * SocketRing;
            // Amber when other machines can reach it.
            const bool open = exposed.count(port) > 0;
            const Vec3 color = open ? signals.warn : signals.ok;
            out.blocks.push_back(Block(px, 0, pz, PostWidth, PostHeight, PostWidth, color));
            out.blocks.push_back(Block(px, PostHeight, pz, PlateWidth, PlateHeight, PlateDepth, signals.stone));
            // The number painted on the plate's front.
            out.labels.push_back({port, px, pz + PlateDepth / 2 + 0.01f, NumberHeight, color, 1, true, PostHeight + PlateHeight / 2});
            const float top = PostHeight + PlateHeight;
            out.boxes.push_back({{px - PlateWidth / 2, 0, pz - PlateDepth}, {px + PlateWidth / 2, top, pz + PlateDepth},
                {"Port " + port,
                    open ? "Listening on the network: other machines can reach it" : "Listening on this machine only",
                    {px, top, pz}}});
        }
    }
}
