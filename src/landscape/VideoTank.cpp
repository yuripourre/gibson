#include "VideoTank.h"

#include "Format.h"
#include "Station.h"
#include "Theme.h"

#include <string>

namespace Gibson
{
    Vec3 VideoPlace(const District& district, bool hasSwap, size_t gpu)
    {
        const StationScale scale = LocalScale();
        const Vec3 center = LocalStationCenter(district);
        return {center.x + LocalVideoX(hasSwap, gpu), scale.padHeight, center.z + scale.tankZ};
    }

    void BuildVideo(const District& district, const VideoState& state, const SystemSnapshot& s, bool dark, LandGeometry& out)
    {
        const Palette& palette = PaletteFor(dark);
        const Signals& signals = SignalsFor(dark);
        StationScale scale = LocalScale();
        const bool hasSwap = s.swapTotal > 0;
        scale.videoX = LocalVideoX(hasSwap);
        const Vec3 center = LocalStationCenter(district);
        const size_t count = s.gpus.size();
        for (size_t i = 0; i < count; ++i)
        {
            const VideoMemory& gpu = s.gpus[i];
            const float fill = i < state.used.size() ? state.used[i] : 0.0f;
            BuildStationVideo(center.x, center.z, scale, true, fill, signals, out, nullptr, {}, {}, {}, i);
            const Vec3 at = VideoPlace(district, hasSwap, i);
            const float labelZ = at.z + scale.tankDepth / 2 + TankLabelGap;
            // "vram 12%", or with several GPUs "vram1 12%", "shared2 3%".
            const std::string kind = gpu.shared ? "shared" : "vram";
            const std::string label = count > 1 ? kind + std::to_string(i + 1) : kind;
            out.labels.push_back(PadLabel(label + " " + Percent(fill), at.x, labelZ, TankLabelHeight, palette.subtext));
            std::string detail = VideoDetail(gpu);
            out.boxes.push_back({{at.x - scale.tankWidth / 2, at.y, at.z - scale.tankDepth / 2},
                {at.x + scale.tankWidth / 2, at.y + scale.tankHeight, at.z + scale.tankDepth / 2 + 0.1f},
                {VideoTitle(s.gpus, i), detail, {at.x, at.y + scale.tankHeight, at.z}}});
        }
    }
}
