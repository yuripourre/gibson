#include "MemoryTank.h"

#include "Format.h"
#include "Station.h"
#include "Theme.h"

#include <string>

namespace Gibson
{
    namespace
    {
        constexpr float TankX = 2.7f;
        constexpr float SwapGap = 1.1f;
        constexpr float TankZ = -0.8f;
        constexpr float TankWidth = 0.85f;
        constexpr float TankHeight = 2.2f;
        constexpr float TankDepth = 0.3f;
        constexpr float TankInset = 0.15f;
        constexpr float LabelHeight = 0.28f;
    }

    Vec3 MemoryPlace(const District& district)
    {
        return {district.ox + TankX, 0, district.oz + TankZ};
    }

    Vec3 SwapPlace(const District& district)
    {
        return {district.ox + TankX + SwapGap, 0, district.oz + TankZ};
    }

    void BuildMemory(const District& district, const MemoryState& state, const SystemSnapshot& s, bool dark, LandGeometry& out)
    {
        const Palette& palette = PaletteFor(dark);
        const Signals& signals = SignalsFor(dark);
        const Vec3 at = MemoryPlace(district);
        BuildTank(at, TankWidth, TankHeight, TankDepth, TankInset, state.used, signals.stone, Pressure(signals.trace, signals, (state.used - 0.15f) / 0.85f),
            out);

        const float labelZ = at.z + TankDepth / 2 + 0.55f;
        out.labels.push_back({"ram " + Percent(state.used), at.x, labelZ, LabelHeight, palette.subtext, 1});
        std::string detail = FormatSize(s.memUsed) + " of " + FormatSize(s.memTotal) + " in use\n" + "Stalled waiting for memory " +
            std::to_string(static_cast<int>(s.memPressure)) + "% of the time";
        if (state.killed > 0)
        {
            const std::string killed = std::to_string(state.killed) + (state.killed == 1 ? " process" : " processes") + " killed for memory";
            out.labels.push_back({killed, at.x, labelZ + LabelHeight + 0.15f, LabelHeight, TextColorsFor(dark).alert, 1});
            detail += "\n" + killed + " in the last hour";
        }
        out.boxes.push_back({{at.x - TankWidth / 2, 0, at.z - TankDepth / 2}, {at.x + TankWidth / 2, TankHeight, at.z + TankDepth / 2 + 0.1f},
            {"Memory", detail, {at.x, TankHeight, at.z}}});

        if (s.swapTotal <= 0)
        {
            return;
        }
        const Vec3 swap = SwapPlace(district);
        BuildTank(swap, TankWidth, TankHeight, TankDepth, TankInset, state.swap, signals.stone,
            Pressure(signals.trace, signals, (state.swap - 0.15f) / 0.85f), out);
        out.labels.push_back({"swap " + Percent(state.swap), swap.x, labelZ, LabelHeight, palette.subtext, 1});
        out.boxes.push_back({{swap.x - TankWidth / 2, 0, swap.z - TankDepth / 2}, {swap.x + TankWidth / 2, TankHeight, swap.z + TankDepth / 2 + 0.1f},
            {"Swap", FormatSize(s.swapUsed) + " of " + FormatSize(s.swapTotal) + " in use", {swap.x, TankHeight, swap.z}}});
    }
}
