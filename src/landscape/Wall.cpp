#include "Wall.h"

#include "Format.h"
#include "Station.h"
#include "Theme.h"

#include <algorithm>

namespace Gibson
{
    void BuildWall(const District& district, float, const std::vector<Disk>& disks, const std::vector<float>& fills,
        const std::vector<float>& io, float stall, double stalled, bool dark, LandGeometry& out)
    {
        const Vec3 frame = Pressure(SignalsFor(dark).stone, SignalsFor(dark), stall);
        const Palette& palette = PaletteFor(dark);
        const Signals& signals = SignalsFor(dark);
        const StationScale scale = LocalScale();
        const Vec3 center = LocalStationCenter(district);
        const float rowZ = center.z + scale.pieceZ;
        const float baseY = scale.padHeight;
        const size_t count = std::min({disks.size(), fills.size(), io.size()});
        std::vector<StationDisk> stationDisks;
        stationDisks.reserve(count);
        for (size_t i = 0; i < count; ++i)
        {
            const Disk& disk = disks[i];
            const float fill = fills[i];
            StationDisk entry;
            entry.fill = fill;
            entry.io = io[i];
            entry.label = disk.path + "  ·  " + Percent(fill) + " of " + FormatSize(disk.total);
            entry.hoverTitle = disk.path;
            entry.hoverDetail = FormatSize(disk.used) + " of " + FormatSize(disk.total) + " used (" + Percent(fill) + ")\n" +
                FormatRate(disk.ioRate) + " disk I/O · I/O stalled " + std::to_string(static_cast<int>(stalled)) + "%";
            const float dx = center.x + scale.diskX + static_cast<float>(i) * scale.diskStep;
            entry.pickAnchor = {dx, baseY + scale.tankHeight, rowZ};
            entry.labelColor = palette.subtext;
            stationDisks.push_back(std::move(entry));
        }
        BuildStationDisks(center.x + scale.diskX, rowZ, baseY, scale, frame, signals, stationDisks, out, {});
    }
}
