#include "Apps.h"

#include "CommandGauges.h"
#include "Format.h"
#include "Theme.h"

#include <algorithm>

namespace Gibson
{
    namespace
    {
        constexpr double SmallMemory = 20e6;
        constexpr float SmallLoad = 0.01f;
        constexpr float FirstColumn = 4.2f;
        constexpr float ColumnStep = 1.15f;
        constexpr float FrontRow = 2.9f;
        constexpr float RowStep = 1.25f;
        constexpr float Footprint = 0.5f;
        constexpr float LabelHeight = 0.15f;
        constexpr float PaneWidth = 0.42f;
        constexpr float PaneHeight = 0.06f;
        constexpr float PaneGap = 0.07f;
    }

    Vec3 AppPlace(const District& district, size_t slot)
    {
        // Front row first, filling outward from the obelisk.
        return {district.ox + FirstColumn + static_cast<float>(slot / 2) * ColumnStep, 0,
            district.oz + FrontRow - static_cast<float>(slot % 2) * RowStep};
    }

    std::vector<std::string> AppsWorthShowing(const std::vector<RunningApp>& apps, const std::vector<std::string>& slots)
    {
        std::vector<std::string> names;
        std::vector<const RunningApp*> fresh;
        for (const RunningApp& app : apps)
        {
            if (std::find(slots.begin(), slots.end(), app.name) != slots.end())
            {
                names.push_back(app.name);
            }
            else if (app.memory >= SmallMemory || app.cpu >= SmallLoad)
            {
                fresh.push_back(&app);
            }
        }
        std::stable_sort(fresh.begin(), fresh.end(), [](const RunningApp* a, const RunningApp* b) { return a->memory > b->memory; });
        for (const RunningApp* app : fresh)
        {
            names.push_back(app->name);
        }
        return names;
    }

    void BuildApps(const District& district, const std::vector<LandApp>& apps, const std::vector<OpenWindow>& windows, bool dark,
        LandGeometry& out)
    {
        const Palette& palette = PaletteFor(dark);
        const Signals& signals = SignalsFor(dark);
        for (size_t slot = 0; slot < apps.size(); ++slot)
        {
            const LandApp& app = apps[slot];
            if (app.name.empty())
            {
                continue;
            }
            const Vec3 place = AppPlace(district, slot);
            const float x = place.x, z = place.z;
            out.blocks.push_back(Block(x, 0, z, Footprint, app.height, Footprint, LoadColor(signals, app.load)));
            out.labels.push_back({ShortLabel(app.name), x, z + Footprint / 2 + 0.2f, LabelHeight, palette.subtext, 1});

            const RunningApp& exact = app.exact;
            const std::vector<const OpenWindow*> own = WindowsOf(windows, exact.desktopId);
            std::string detail = FormatSize(exact.memory) + " · " + Percent(exact.cpu) + " CPU · " + std::to_string(exact.processes) +
                (exact.processes == 1 ? " process" : " processes");
            if (!own.empty())
            {
                detail += "\n" + std::to_string(own.size()) + (own.size() == 1 ? " window" : " windows") + " · click to focus the latest";
            }
            out.boxes.push_back({{x - Footprint / 2, 0, z - Footprint / 2}, {x + Footprint / 2, app.height, z + Footprint / 2},
                {app.name, detail, {x, app.height, z}, own.empty() ? 0 : own.front()->id}});

            // Its windows as panes stacked above it, the latest at the bottom.
            for (size_t i = 0; i < std::min(own.size(), MaxPanes); ++i)
            {
                const OpenWindow& window = *own[i];
                const float y = app.height + PaneGap + static_cast<float>(i) * (PaneHeight + PaneGap);
                const Vec3 color = window.focused ? signals.ok : window.minimized ? signals.stone : Lighten(signals.trace, 0.25f);
                out.blocks.push_back(Block(x, y, z, PaneWidth, PaneHeight, PaneWidth, color));
                std::string about = app.name + (window.focused ? " · focused" : window.minimized ? " · minimized" : "") + "\nClick to focus it";
                if (i + 1 == MaxPanes && own.size() > MaxPanes)
                {
                    about += "\n" + std::to_string(own.size() - MaxPanes) + " more not shown";
                }
                // Easier to hit than to see: the box covers the gap above.
                out.boxes.push_back({{x - PaneWidth / 2, y, z - PaneWidth / 2}, {x + PaneWidth / 2, y + PaneHeight + PaneGap, z + PaneWidth / 2},
                    {window.title.empty() ? app.name : window.title, about, {x, y + PaneHeight, z}, window.id}});
            }
        }
    }
}
