#include "ContainerYard.h"

#include "Format.h"
#include "Theme.h"

#include <algorithm>

namespace Gibson
{
    namespace
    {
        constexpr float FirstColumn = 4.2f;
        constexpr float ColumnStep = 1.15f;
        constexpr float FrontRow = 2.9f;
        constexpr float RowStep = 1.25f;
        constexpr float BoxLength = 0.8f;
        constexpr float BoxDepth = 0.45f;
        constexpr float Lid = 0.05f;
        constexpr float LabelHeight = 0.15f;
        constexpr float MaxIcon = 0.5f;
    }

    void BuildContainers(const District& district, const std::vector<LandContainer>& containers, bool dark, LandGeometry& out)
    {
        const Palette& palette = PaletteFor(dark);
        const Signals& signals = SignalsFor(dark);
        for (size_t slot = 0; slot < containers.size(); ++slot)
        {
            const LandContainer& container = containers[slot];
            if (container.name.empty())
            {
                continue;
            }
            // Front row first, filling outward from the obelisk.
            const float x = district.ox - FirstColumn - static_cast<float>(slot / 2) * ColumnStep;
            const float z = district.oz + FrontRow - static_cast<float>(slot % 2) * RowStep;
            const RunningContainer& exact = container.exact;
            out.blocks.push_back(Block(x, 0, z, BoxLength, container.height, BoxDepth, LoadColor(signals, container.load)));
            const bool podman = exact.engine == "podman";
            const Vec3 engine = podman ? signals.up : signals.down;
            out.blocks.push_back(Block(x, container.height, z, BoxLength, Lid, BoxDepth, engine));
            out.labels.push_back({ShortLabel(container.name), x, z + BoxDepth / 2 + 0.2f, LabelHeight, palette.subtext, 1});
            // The engine's mascot painted on the front: Docker's whale, podman's seal.
            const float icon = std::min(MaxIcon, container.height * 0.8f);
            out.labels.push_back({podman ? "🦭" : "🐳", x, z + BoxDepth / 2 + 0.01f, icon, engine, 1, true, container.height / 2});
            const float top = container.height + Lid;
            out.boxes.push_back({{x - BoxLength / 2, 0, z - BoxDepth / 2}, {x + BoxLength / 2, top, z + BoxDepth / 2},
                {container.name,
                    (exact.image.empty() ? "" : exact.image + " · ") + exact.engine + "\n" + FormatSize(exact.memory) + " · " + Percent(exact.cpu) +
                        " CPU · " + std::to_string(exact.processes) + (exact.processes == 1 ? " process" : " processes"),
                    {x, top, z}}});
        }
    }
}
