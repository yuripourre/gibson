#include "Apps.h"

#include "CommandGauges.h"
#include "Format.h"
#include "ServiceModel.h"
#include "Theme.h"

#include <glib.h>

#include <algorithm>

namespace Gibson
{
    namespace
    {
        constexpr double SmallMemory = 20e6;
        constexpr float SmallLoad = 0.01f;
        constexpr float PadGap = 0.9f;
        constexpr float ColumnStep = 1.15f;
        constexpr size_t Rows = 4;
        constexpr float FrontRow = 1.6f;
        constexpr float RowStep = 1.05f;
        constexpr float MatDepth = 4.2f;
        constexpr float MatMargin = 0.35f;
        constexpr float Footprint = 0.5f;
        constexpr float LabelHeight = 0.15f;
        constexpr float CapHeight = 0.06f;
        constexpr float CapGap = 0.03f;
        // The lit plate on top of the dark column, in the load's color.
        constexpr float ScreenHeight = 0.05f;
        constexpr float ScreenWidth = 0.8f;
        constexpr float ScreenGlow = 0.35f;
        constexpr float IconSize = 0.4f;
        constexpr float IconLift = 0.05f;
        // A command's model in the icon's place: no taller than the icon, no wider than the building.
        constexpr float CommandModelHeight = 0.4f;
        // The Claude lamp on the building's front, just under its lit plate.
        constexpr float LampWidth = 0.14f;
        constexpr float LampHeight = 0.07f;
        constexpr float LampDepth = 0.03f;
        constexpr float LampDrop = 0.1f;
        constexpr float LampGlow = 0.85f;
        constexpr char KeySeparator = '\x1f';
        constexpr char StarredTitle = '*';

        Vec3 LampColor(const Signals& signals, ClaudeState state)
        {
            switch (state)
            {
            case ClaudeState::Working: return signals.trace;
            case ClaudeState::Waiting: return Lighten(signals.hot, 0.1f);
            case ClaudeState::Done: return signals.ok;
            default: return Lighten(signals.stone, 0.35f);
            }
        }

        bool StarredWindow(const OpenWindow* window)
        {
            return window != nullptr && !window->title.empty() && window->title.front() == StarredTitle;
        }
    }

    Vec3 AppPlace(const District& district, size_t slot)
    {
        // As deep as the pad: each column from the front back, then the next one outward.
        return {district.ox + district.padRight + PadGap + static_cast<float>(slot / Rows) * ColumnStep, 0,
            district.oz + FrontRow - static_cast<float>(slot % Rows) * RowStep};
    }

    float AppWireGutterX(const District& district)
    {
        constexpr float GutterMargin = 0.35f;
        const float lastColumn = static_cast<float>(std::max<size_t>(district.appColumns, 1) - 1);
        return district.ox + district.padRight + PadGap + lastColumn * ColumnStep + GutterMargin;
    }

    size_t AppColumnsUsed(const std::vector<LandApp>& apps)
    {
        size_t columns = 0;
        for (size_t slot = 0; slot < apps.size(); ++slot)
        {
            columns = apps[slot].name.empty() ? columns : slot / Rows + 1;
        }
        return columns;
    }

    std::string AppKey(const std::string& app, uint64_t windowId)
    {
        return windowId == 0 ? app : app + KeySeparator + std::to_string(windowId);
    }

    std::string AppKeyApp(const std::string& key)
    {
        return key.substr(0, key.find(KeySeparator));
    }

    uint64_t AppKeyWindow(const std::string& key)
    {
        const size_t at = key.find(KeySeparator);
        return at == std::string::npos ? 0 : std::stoull(key.substr(at + 1));
    }

    std::vector<std::string> AppPlaceKeys(const std::vector<std::string>& names, const std::vector<RunningApp>& apps,
        const std::vector<OpenWindow>& windows)
    {
        std::vector<std::string> keys;
        for (const std::string& name : names)
        {
            std::vector<const OpenWindow*> own;
            for (const RunningApp& app : apps)
            {
                if (app.name == name)
                {
                    own = WindowsOf(windows, app.desktopId);
                }
            }
            for (const OpenWindow* window : own)
            {
                keys.push_back(AppKey(name, window->id));
            }
            if (own.empty())
            {
                keys.push_back(AppKey(name, 0));
            }
        }
        return keys;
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

    AppIconChoice AppIconChoiceFor(const RunningApp& app)
    {
        const bool command = !app.foreground.empty();
        return {command ? app.foreground : app.desktopId.empty() ? app.iconFile : app.desktopId, command ? std::string{} : app.iconFile,
            command ? app.desktopId : std::string{}};
    }

    const ServiceSpec* CommandService(const ServiceCatalog* services, const RunningApp& app)
    {
        const ServiceSpec* service = services != nullptr && !app.foreground.empty() ? services->ForProcess(app.foreground) : nullptr;
        return service != nullptr && !service->model.empty() ? service : nullptr;
    }

    std::vector<uint64_t> WantedPreviews(const std::vector<LandScreen>& screens, size_t max, const std::function<bool(const LandScreen&)>& visible)
    {
        std::vector<const LandScreen*> shown;
        for (const LandScreen& screen : screens)
        {
            if (visible(screen))
            {
                shown.push_back(&screen);
            }
        }
        std::stable_sort(shown.begin(), shown.end(), [](const LandScreen* a, const LandScreen* b) { return a->recency < b->recency; });
        std::vector<uint64_t> ids;
        for (size_t i = 0; i < shown.size() && i < max; ++i)
        {
            ids.push_back(shown[i]->windowId);
        }
        return ids;
    }

    void BuildApps(const District& district, const std::vector<LandApp>& apps, const std::vector<OpenWindow>& windows, bool dark,
        LandGeometry& out,
        const std::set<uint64_t>& previewed, const ServiceCatalog* services, const ModelRoam& roam)
    {
        const Palette& palette = PaletteFor(dark);
        const Signals& signals = SignalsFor(dark);
        if (const size_t columns = AppColumnsUsed(apps); columns > 0)
        {
            const float z = district.oz;
            const float from = district.ox + district.padRight + PadGap - Footprint / 2 - MatMargin;
            const float to = from + static_cast<float>(columns - 1) * ColumnStep + Footprint + 2 * MatMargin;
            out.flows.push_back(Flow(from, z, to, z, MatDepth, FlowKind::Mat, 0, 0, signals.haze, dark ? 0.3f : 0.4f));
        }
        for (size_t slot = 0; slot < apps.size(); ++slot)
        {
            const LandApp& app = apps[slot];
            if (app.name.empty())
            {
                continue;
            }
            const Vec3 place = AppPlace(district, slot);
            const float x = place.x, z = place.z;
            const OpenWindow* window = nullptr;
            for (const OpenWindow& candidate : windows)
            {
                window = candidate.id == app.windowId && app.windowId != 0 ? &candidate : window;
            }
            const Vec3 screen = StarredWindow(window) ? signals.warn : LoadColor(signals, app.load);
            out.blocks.push_back(Block(x, 0, z, Footprint, app.height - ScreenHeight, Footprint, palette.casing));
            out.blocks.push_back(Lit(Block(x, app.height - ScreenHeight, z, Footprint * ScreenWidth, ScreenHeight, Footprint * ScreenWidth, screen), ScreenGlow));
            const RunningApp& exact = app.exact;
            const size_t count = WindowsOf(windows, exact.desktopId).size();
            std::string detail = FormatSize(exact.memory) + " · " + Percent(exact.cpu) + " CPU · " + std::to_string(exact.processes) +
                (exact.processes == 1 ? " process" : " processes");
            if (window)
            {
                detail += std::string("\n") + app.name + (count > 1 ? " · " + std::to_string(count) + " windows" : "") +
                    (window->focused ? " · focused" : window->minimized ? " · minimized" : "");
                if (!exact.foreground.empty())
                {
                    detail += "\nRunning " + exact.foreground;
                }
                if (const std::string line = ClaudeLampLine(app.claude, g_get_home_dir()); !line.empty())
                {
                    detail += "\n" + line;
                }
                detail += "\nClick to focus it";
            }
            if (app.claude.state != ClaudeState::None)
            {
                const float y = std::max(0.02f, app.height - ScreenHeight - LampDrop - LampHeight);
                out.blocks.push_back(Lit(Block(x, y, z + Footprint / 2 + LampDepth / 2, LampWidth, LampHeight, LampDepth, LampColor(signals, app.claude.state)), LampGlow));
            }
            const std::string title = window && !window->title.empty() ? window->title : app.name;
            const std::string shown = WithoutLeadingSymbols(title);
            out.labels.push_back({ShortLabel(shown.empty() ? app.name : shown), x, z + Footprint / 2 + 0.2f, LabelHeight, palette.subtext, 1});
            if (window)
            {
                const Vec3 color = window->focused ? signals.ok : window->minimized ? signals.stone : Lighten(signals.trace, 0.25f);
                out.blocks.push_back(Block(x, app.height + CapGap, z, Footprint, CapHeight, Footprint, color));
            }
            float pickTop = app.height + (window ? CapGap + CapHeight : 0);
            // What the building's own box reaches: all of pickTop, but for a model off walking.
            float boxTop = 0;
            const LandPick pick{title, detail, {x, app.height, z}, window ? window->id : 0, {}, exact.desktopId};
            const AppIconChoice icon = AppIconChoiceFor(exact);
            // A terminal running a service with a model (Claude Code, say) wears the model.
            const ServiceSpec* command = CommandService(services, exact);
            const std::shared_ptr<const ModelMesh> model = command != nullptr ? ServiceModel(command->model) : nullptr;
            if (model)
            {
                // On the building's top, facing the front, as the icon would;
                // one that roams walks off it, a click on it still focusing the window.
                const float scale = std::min(CommandModelHeight / model->size.y, Footprint / std::max({model->size.x, model->size.z, 1e-3f}));
                const float stand = pickTop + IconLift;
                const ModelRoam still{};
                const bool away = AddRoamingModel(out, model, "app:" + app.key, {x, stand, z}, scale, {1, 1, 1}, true, command->roams ? roam : still, pick);
                pickTop = stand + scale * model->size.y;
                boxTop = away ? stand : pickTop;
            }
            else if (!icon.id.empty())
            {
                // Standing on the building's top, facing the front. A terminal
                // wears the command it is running; the desktop id stays what a
                // click focuses, and what we fall back to when that command has no picture.
                const float top = pickTop + IconLift;
                out.icons.push_back({icon.id, x, top + IconSize / 2, z, IconSize, icon.file, icon.fallback});
                // The icon sits above the cap; clicks on it should still focus the app.
                pickTop += IconLift + IconSize;
            }
            out.boxes.push_back({{x - Footprint / 2, 0, z - Footprint / 2}, {x + Footprint / 2, model ? boxTop : pickTop, z + Footprint / 2}, pick});
            if (window)
            {
                // Above the icon, which stays put whether or not a picture has come
                // (or the model is home).
                const float bottom = pickTop + IconLift;
                out.screens.push_back({window->id, x, bottom, z, static_cast<size_t>(window - windows.data())});
                if (previewed.count(window->id) != 0)
                {
                    out.boxes.push_back({{x - ScreenSize / 2, bottom, z - Footprint / 2}, {x + ScreenSize / 2, bottom + ScreenSize, z + Footprint / 2}, pick});
                }
            }
        }
    }
}
