#include "Wall.h"

#include "Format.h"
#include "Station.h"
#include "Theme.h"

#include <algorithm>
#include <cmath>

namespace Gibson
{
    std::string FullInText(double seconds)
    {
        if (seconds <= 0)
        {
            return {};
        }
        const long hours = std::lround(seconds / 3600);
        if (hours < 48)
        {
            return "full in ~" + std::to_string(std::max(1L, hours)) + (hours <= 1 ? " hour" : " hours");
        }
        return "full in ~" + std::to_string(std::lround(seconds / 86400)) + " days";
    }

    void BuildWall(const District& district, float, const std::vector<Disk>& disks, const std::vector<float>& fills,
        const std::vector<float>& io, float stall, double stalled, bool dark, LandGeometry& out)
    {
        const Vec3 frame = Pressure(SignalsFor(dark).stone, SignalsFor(dark), stall);
        const Palette& palette = PaletteFor(dark);
        const Signals& signals = SignalsFor(dark);
        const TextColors& text = TextColorsFor(dark);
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
            const std::string eta = FullInText(disk.fullIn);
            StationDisk entry;
            entry.fill = fill;
            entry.io = io[i];
            entry.label = disk.path + "  ·  " + Percent(fill) + " of " + FormatSize(disk.total) + (eta.empty() ? "" : "  ·  " + eta);
            entry.hoverTitle = disk.path;
            entry.hoverDetail = FormatSize(disk.used) + " of " + FormatSize(disk.total) + " used (" + Percent(fill) + ")" +
                (eta.empty() ? "" : ", " + eta) + "\n" + FormatRate(disk.ioRate) + " disk I/O · I/O stalled " +
                std::to_string(static_cast<int>(stalled)) + "%";
            const float dx = center.x + scale.diskX + static_cast<float>(i) * scale.diskStep;
            entry.pickAnchor = {dx, baseY + scale.tankHeight, rowZ};
            entry.labelColor = eta.empty() ? palette.subtext : text.warn;
            stationDisks.push_back(std::move(entry));
        }
        BuildStationDisks(center.x + scale.diskX, rowZ, baseY, scale, frame, signals, stationDisks, out, {});
    }
}
