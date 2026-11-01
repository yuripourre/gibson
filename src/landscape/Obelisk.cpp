#include "Obelisk.h"

#include "Format.h"
#include "Station.h"
#include "Theme.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace Gibson
{
    namespace
    {
        constexpr float CoreRing = 1.25f;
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

        size_t ArcPlace(size_t slot)
        {
            const size_t middle = MaxListening / 2;
            const size_t step = (slot + 1) / 2;
            return slot % 2 == 1 ? middle - step : middle + step;
        }
    }

    float HeatOf(double celsius)
    {
        return std::clamp(static_cast<float>((celsius - 45) / (95 - 45)), 0.0f, 1.0f);
    }

    void BuildObelisk(const District& district, const ObeliskState& state, const SystemSnapshot& s, bool dark, LandGeometry& out)
    {
        const Palette& palette = PaletteFor(dark);
        const Signals& signals = SignalsFor(dark);
        const StationScale scale = LocalScale();
        const Vec3 center = LocalStationCenter(district);
        const float ox = center.x;
        const float oz = center.z;
        const Vec3 padColor = Lighten(Pressure(signals.stone, signals, state.stall), scale.padLighten);
        BuildStationPad(ox, oz, scale, padColor, out);

        const float pz = oz + scale.pieceZ;
        const Vec3 glow = state.celsius > 0 ? LoadColor(signals, HeatOf(state.celsius)) : LoadColor(signals, state.cpu);
        const float heat = state.celsius > 0 ? HeatOf(state.celsius) : state.cpu;
        const float top = BuildPyramid(ox, scale.padHeight, pz, scale.size, glow, out, 0.15f + 0.35f * heat);

        const std::vector<float>& cores = state.cores;
        const size_t count = cores.size();
        const bool twoRings = count > OneRingCores;
        for (size_t i = 0; i < count; ++i)
        {
            const float radius = twoRings ? (i % 2 == 0 ? OuterRing : InnerRing) : CoreRing;
            const float angle = Pi / 2 - 2 * Pi * static_cast<float>(i) / static_cast<float>(count);
            const float width = std::min(0.3f, 2 * Pi * radius / static_cast<float>(twoRings ? (count + 1) / 2 : count) * 0.55f);
            const float height = CoreBase + cores[i] * CoreRise;
            const float x = ox + std::cos(angle) * radius;
            const float z = pz + std::sin(angle) * radius;
            out.blocks.push_back(Lit(Block(x, scale.padHeight, z, width, height, width, LoadColor(signals, cores[i])), cores[i] * 0.5f));
            const float busy = i < s.cores.size() ? s.cores[i] : cores[i];
            out.boxes.push_back({{x - width / 2, scale.padHeight, z - width / 2}, {x + width / 2, scale.padHeight + height, z + width / 2},
                {"Core " + std::to_string(i), Percent(busy) + " busy", {x, scale.padHeight + height, z}}});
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
        const float half = PyramidBaseWidth * scale.size / 2;
        out.boxes.push_back({{ox - half, 0, pz - half}, {ox + half, top, pz + half}, {"CPU", detail, {ox, top, pz}}});
        out.boxes.push_back({{ox - scale.padWidth / 2, 0, oz - scale.padDepth / 2}, {ox + scale.padWidth / 2, scale.padHeight, oz + scale.padDepth / 2},
            {"CPU", detail, {ox, top, pz}}});
    }

    void BuildSockets(const District& district, const std::vector<std::string>& slots, const std::set<std::string>& exposed, bool dark,
        LandGeometry& out)
    {
        const Signals& signals = SignalsFor(dark);
        const Vec3 center = LocalStationCenter(district);
        for (size_t slot = 0; slot < std::min(slots.size(), MaxListening); ++slot)
        {
            const std::string& port = slots[slot];
            if (port.empty())
            {
                continue;
            }
            const float along = static_cast<float>(ArcPlace(slot)) / static_cast<float>(MaxListening - 1);
            const float angle = Pi * (0.06f + 0.88f * along);
            const float px = center.x + std::cos(angle) * SocketRing;
            const float pz = center.z + std::sin(angle) * SocketRing;
            const bool open = exposed.count(port) > 0;
            const Vec3 color = open ? signals.warn : signals.ok;
            out.blocks.push_back(Block(px, 0, pz, PostWidth, PostHeight, PostWidth, color));
            out.blocks.push_back(Block(px, PostHeight, pz, PlateWidth, PlateHeight, PlateDepth, signals.stone));
            const TextColors& text = TextColorsFor(dark);
            out.labels.push_back({port, px, pz + PlateDepth / 2 + 0.01f, NumberHeight, open ? text.warn : text.ok, 1, true, PostHeight + PlateHeight / 2});
            const float top = PostHeight + PlateHeight;
            out.boxes.push_back({{px - PlateWidth / 2, 0, pz - PlateDepth}, {px + PlateWidth / 2, top, pz + PlateDepth},
                {"Port " + port,
                    open ? "Listening on the network: other machines can reach it" : "Listening on this machine only",
                    {px, top, pz}}});
        }
    }
}
