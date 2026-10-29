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
        constexpr float CoreRingHeight = 0.15f;
        constexpr float CoreRingStep = 0.2f;
        constexpr float PlinthHeight = 0.2f;
        constexpr float LabelHeight = 0.28f;
        constexpr size_t MaxListening = 16;
        constexpr float SignHeight = 0.34f;
        constexpr float SocketHeight = 0.3f;
        constexpr float SocketRing = 1.8f;
    }

    void BuildObelisk(const District& district, const std::vector<float>& cores, float cpu, float memory, const SystemSnapshot& s,
        Vec3 horizon, bool dark, LandGeometry& out)
    {
        const Palette& palette = PaletteFor(dark);
        const Signals& signals = SignalsFor(dark);
        const float ox = district.ox, oz = district.oz;
        out.blocks.push_back(Block(ox, 0, oz, 2.1f, PlinthHeight, 2.1f, signals.stone));
        float y = PlinthHeight + 0.03f;
        for (float core : cores)
        {
            const float width = 0.95f + core * 0.55f;
            out.blocks.push_back(Block(ox, y, oz, width, CoreRingHeight, width, LoadColor(signals, core)));
            y += CoreRingStep;
        }
        out.blocks.push_back(Block(ox, y, oz, 0.6f, 0.3f, 0.6f, Lerp(signals.stone, horizon, 0.5f)));
        const float top = y + 0.3f;

        float peak = 0;
        for (float core : s.cores)
        {
            peak = std::max(peak, core);
        }
        out.labels.push_back({"CPU " + Percent(cpu) + "  ·  memory " + Percent(memory), ox, oz + 1.9f + 0.6f, LabelHeight, palette.subtext, 1});
        out.boxes.push_back({{ox - 1.05f, 0, oz - 1.05f}, {ox + 1.05f, top, oz + 1.05f},
            {"System",
                "CPU " + Percent(s.cpu) + " over " + std::to_string(s.cores.size()) + " cores, busiest " + Percent(peak) + "\n" + "Memory " +
                    FormatSize(s.memUsed) + " of " + FormatSize(s.memTotal) + " · swap " + FormatSize(s.swapUsed) + " · pressure " +
                    std::to_string(static_cast<int>(s.memPressure)) + "%",
                {ox, top, oz}}});
    }

    void BuildSockets(const District& district, const std::vector<int>& listening, bool dark, LandGeometry& out)
    {
        const Signals& signals = SignalsFor(dark);
        const size_t ports = std::min(listening.size(), MaxListening);
        for (size_t i = 0; i < ports; ++i)
        {
            // Facing the world: an arc across the front of the obelisk.
            const float along = ports == 1 ? 0.5f : static_cast<float>(i) / static_cast<float>(ports - 1);
            const float angle = Pi * (0.12f + 0.76f * along);
            const float px = district.ox + std::cos(angle) * SocketRing, pz = district.oz + std::sin(angle) * SocketRing;
            const std::string port = std::to_string(listening[i]);
            out.blocks.push_back(Block(px, 0, pz, 0.22f, SocketHeight, 0.22f, signals.ok));
            out.labels.push_back({port, px, pz, SignHeight, signals.ok, 1, true, SocketHeight + 0.06f});
            out.boxes.push_back({{px - 0.15f, 0, pz - 0.15f}, {px + 0.15f, SocketHeight, pz + 0.15f},
                {"Port " + port, "Something on this machine is listening here", {px, SocketHeight, pz}}});
        }
    }
}
