#include "Wall.h"

#include "Format.h"
#include "Theme.h"

#include <algorithm>

namespace Gibson
{
    namespace
    {
        // Behind the river's far edge.
        constexpr float WallGap = 4;
        constexpr float WallWidth = 4.5f;
        constexpr float WallGapX = 0.8f;
        constexpr float WallHeight = 2.4f;
        constexpr float LabelHeight = 0.28f;
    }

    void BuildWall(const District& district, float z, const std::vector<Disk>& disks, const std::vector<float>& fills,
        const std::vector<float>& io, bool dark, LandGeometry& out)
    {
        const Palette& palette = PaletteFor(dark);
        const Signals& signals = SignalsFor(dark);
        const float zw = z - WallGap;
        const size_t count = std::min({disks.size(), fills.size(), io.size()});
        const float span = static_cast<float>(count) * WallWidth + (count > 0 ? static_cast<float>(count - 1) * WallGapX : 0);
        for (size_t i = 0; i < count; ++i)
        {
            const Disk& disk = disks[i];
            const float fill = fills[i];
            const float x = district.ox - span / 2 + WallWidth / 2 + static_cast<float>(i) * (WallWidth + WallGapX);
            out.blocks.push_back(Block(x, 0, zw, WallWidth, WallHeight, 0.35f, signals.stone));
            const Vec3 color = Lighten(Lerp(signals.trace, signals.hot, std::clamp((fill - 0.7f) / 0.25f, 0.0f, 1.0f)), io[i]);
            out.blocks.push_back(Block(x, 0, zw + 0.06f, WallWidth - 0.3f, 0.06f + (WallHeight - 0.2f) * fill, 0.4f, color));
            out.labels.push_back({disk.path + "  ·  " + Percent(fill) + " of " + FormatSize(disk.total), x, zw + 0.75f, LabelHeight, palette.subtext, 1});
            out.boxes.push_back({{x - WallWidth / 2, 0, zw - 0.2f}, {x + WallWidth / 2, WallHeight, zw + 0.3f},
                {disk.path,
                    FormatSize(disk.used) + " of " + FormatSize(disk.total) + " used (" + Percent(fill) + ")\n" + FormatRate(disk.ioRate) + " disk I/O",
                    {x, WallHeight, zw}}});
        }
    }
}
