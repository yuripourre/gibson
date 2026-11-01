#include "MemoryTank.h"

#include "Format.h"
#include "Station.h"
#include "Theme.h"

#include <string>

namespace Gibson
{
    namespace
    {
        constexpr float LabelHeight = 0.28f;
    }

    Vec3 MemoryPlace(const District& district)
    {
        const StationScale scale = LocalScale();
        const Vec3 center = LocalStationCenter(district);
        return {center.x + scale.memoryX, scale.padHeight, center.z + scale.pieceZ};
    }

    Vec3 SwapPlace(const District& district)
    {
        const StationScale scale = LocalScale();
        const Vec3 center = LocalStationCenter(district);
        return {center.x + scale.memoryX + scale.swapGapX, scale.padHeight, center.z + scale.pieceZ};
    }

    void BuildMemory(const District& district, const MemoryState& state, const SystemSnapshot& s, bool dark, LandGeometry& out)
    {
        const Palette& palette = PaletteFor(dark);
        const Signals& signals = SignalsFor(dark);
        const StationScale scale = LocalScale();
        const Vec3 at = MemoryPlace(district);
        BuildTank(at, scale.tankWidth, scale.tankHeight, scale.tankDepth, scale.tankInset, state.used, signals.stone,
            Pressure(signals.trace, signals, (state.used - scale.memoryPressureFloor) / scale.memoryPressureSpan), out);

        const float labelZ = at.z + scale.tankDepth / 2 + 0.55f;
        out.labels.push_back({"ram " + Percent(state.used), at.x, labelZ, LabelHeight, palette.subtext, 1});
        std::string detail = FormatSize(s.memUsed) + " of " + FormatSize(s.memTotal) + " in use\n" + "Stalled waiting for memory " +
            std::to_string(static_cast<int>(s.memPressure)) + "% of the time";
        if (state.killed > 0)
        {
            const std::string killed = std::to_string(state.killed) + (state.killed == 1 ? " process" : " processes") + " killed for memory";
            out.labels.push_back({killed, at.x, labelZ + LabelHeight + 0.15f, LabelHeight, TextColorsFor(dark).alert, 1});
            detail += "\n" + killed + " in the last hour";
        }
        out.boxes.push_back({{at.x - scale.tankWidth / 2, at.y, at.z - scale.tankDepth / 2},
            {at.x + scale.tankWidth / 2, at.y + scale.tankHeight, at.z + scale.tankDepth / 2 + 0.1f},
            {"Memory", detail, {at.x, at.y + scale.tankHeight, at.z}}});

        if (s.swapTotal <= 0)
        {
            return;
        }
        const Vec3 swap = SwapPlace(district);
        BuildTank(swap, scale.tankWidth, scale.tankHeight, scale.tankDepth, scale.tankInset, state.swap, signals.stone,
            Pressure(signals.trace, signals, (state.swap - scale.memoryPressureFloor) / scale.memoryPressureSpan), out);
        out.labels.push_back({"swap " + Percent(state.swap), swap.x, labelZ, LabelHeight, palette.subtext, 1});
        out.boxes.push_back({{swap.x - scale.tankWidth / 2, swap.y, swap.z - scale.tankDepth / 2},
            {swap.x + scale.tankWidth / 2, swap.y + scale.tankHeight, swap.z + scale.tankDepth / 2 + 0.1f},
            {"Swap", FormatSize(s.swapUsed) + " of " + FormatSize(s.swapTotal) + " in use", {swap.x, swap.y + scale.tankHeight, swap.z}}});
    }
}
