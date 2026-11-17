#include "ContainerYard.h"

#include "Format.h"
#include "Theme.h"

#include <algorithm>

namespace Gibson
{
    namespace
    {
        constexpr float PadGap = 1.05f;
        constexpr float ColumnStep = 1.15f;
        constexpr size_t Rows = 4;
        constexpr float FrontRow = 1.6f;
        constexpr float RowStep = 1.05f;
        constexpr float MatDepth = 4.2f;
        constexpr float MatMargin = 0.25f;
        constexpr float BoxLength = 0.8f;
        constexpr float BoxDepth = 0.45f;
        constexpr float Lid = 0.05f;
        // The lit plate on the lid, in the load's color.
        constexpr float ScreenHeight = 0.04f;
        constexpr float ScreenWidth = 0.8f;
        constexpr float ScreenGlow = 0.35f;
        constexpr float LabelHeight = 0.15f;
        constexpr float MaxIcon = 0.5f;
    }

    void BuildContainers(const District& district, const std::vector<LandContainer>& containers, bool dark, LandGeometry& out)
    {
        const Palette& palette = PaletteFor(dark);
        const Signals& signals = SignalsFor(dark);
        size_t columns = 0;
        for (size_t slot = 0; slot < containers.size(); ++slot)
        {
            columns = containers[slot].name.empty() ? columns : slot / Rows + 1;
        }
        if (columns > 0)
        {
            const float from = district.ox - district.padLeft - PadGap + BoxLength / 2 + MatMargin;
            const float to = from - static_cast<float>(columns - 1) * ColumnStep - BoxLength - 2 * MatMargin;
            out.flows.push_back(Flow(from, district.oz, to, district.oz, MatDepth, FlowKind::Mat, 0, 0, signals.haze, dark ? 0.3f : 0.4f));
        }
        for (size_t slot = 0; slot < containers.size(); ++slot)
        {
            const LandContainer& container = containers[slot];
            if (container.name.empty())
            {
                continue;
            }
            // As deep as the pad: each column from the front back, then the next one outward.
            const float x = district.ox - district.padLeft - PadGap - static_cast<float>(slot / Rows) * ColumnStep;
            const float z = district.oz + FrontRow - static_cast<float>(slot % Rows) * RowStep;
            const RunningContainer& exact = container.exact;
            out.blocks.push_back(Block(x, 0, z, BoxLength, container.height, BoxDepth, palette.casing));
            const bool podman = exact.engine == "podman";
            const Vec3 engine = podman ? signals.up : signals.down;
            out.blocks.push_back(Block(x, container.height, z, BoxLength, Lid, BoxDepth, engine));
            out.blocks.push_back(Lit(Block(x, container.height + Lid, z, BoxLength * ScreenWidth, ScreenHeight, BoxDepth * ScreenWidth,
                LoadColor(signals, container.load)), ScreenGlow));
            out.labels.push_back({ShortLabel(container.name), x, z + BoxDepth / 2 + 0.2f, LabelHeight, palette.subtext, 1});
            // The engine's mascot painted on the front: Docker's whale, podman's seal.
            const float icon = std::min(MaxIcon, container.height * 0.8f);
            out.labels.push_back({podman ? "🦭" : "🐳", x, z + BoxDepth / 2 + 0.01f, icon, engine, 1, true, container.height / 2});
            const float top = container.height + Lid + ScreenHeight;
            out.boxes.push_back({{x - BoxLength / 2, 0, z - BoxDepth / 2}, {x + BoxLength / 2, top, z + BoxDepth / 2},
                {container.name,
                    (exact.image.empty() ? "" : exact.image + " · ") + exact.engine + "\n" + FormatSize(exact.memory) + " · " + Percent(exact.cpu) +
                        " CPU · " + std::to_string(exact.processes) + (exact.processes == 1 ? " process" : " processes"),
                    {x, top, z}}});
        }
    }
}
