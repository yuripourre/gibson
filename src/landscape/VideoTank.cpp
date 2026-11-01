#include "VideoTank.h"

#include "Format.h"
#include "Station.h"
#include "Theme.h"

#include <string>

namespace Gibson
{
    Vec3 VideoPlace(const District& district, bool hasSwap)
    {
        const StationScale scale = LocalScale();
        const Vec3 center = LocalStationCenter(district);
        return {center.x + LocalVideoX(hasSwap), scale.padHeight, center.z + scale.pieceZ};
    }

    void BuildVideo(const District& district, const VideoState& state, const SystemSnapshot& s, bool dark, LandGeometry& out)
    {
        if (s.vramTotal <= 0)
        {
            return;
        }
        const Palette& palette = PaletteFor(dark);
        const Signals& signals = SignalsFor(dark);
        StationScale scale = LocalScale();
        const bool hasSwap = s.swapTotal > 0;
        scale.videoX = LocalVideoX(hasSwap);
        const Vec3 center = LocalStationCenter(district);
        BuildStationVideo(center.x, center.z, scale, true, state.used, signals, out);
        const Vec3 at = VideoPlace(district, hasSwap);
        const float labelZ = at.z + scale.tankDepth / 2 + TankLabelGap;
        out.labels.push_back(PadLabel("vram " + Percent(state.used), at.x, labelZ, TankLabelHeight, palette.subtext));
        std::string detail = FormatSize(s.vramUsed) + " of " + FormatSize(s.vramTotal);
        if (!s.vramName.empty())
        {
            detail += "\n" + s.vramName;
        }
        out.boxes.push_back({{at.x - scale.tankWidth / 2, at.y, at.z - scale.tankDepth / 2},
            {at.x + scale.tankWidth / 2, at.y + scale.tankHeight, at.z + scale.tankDepth / 2 + 0.1f},
            {"Video", detail, {at.x, at.y + scale.tankHeight, at.z}}});
    }
}
