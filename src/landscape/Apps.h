#pragma once

#include "LandParts.h"
#include "OpenWindows.h"
#include "SystemMonitor.h"

#include <string>
#include <vector>

namespace Gibson
{
    // Apps shown at once.
    constexpr size_t MaxApps = 24;

    // An app's building in its place: quantized for drawing, exact for its
    // hover card. An app with open windows stands once per window, so `key`
    // (AppKey) names the place and `windowId` the window it shows, 0 for an
    // app without one. No name means the place is free.
    struct LandApp
    {
        std::string name;
        float height{};
        float load{};
        RunningApp exact;
        std::string key;
        uint64_t windowId{};
    };

    // The key of the place for `app`'s window `windowId` (0 for none), and
    // its parts back.
    std::string AppKey(const std::string& app, uint64_t windowId);
    std::string AppKeyApp(const std::string& key);
    uint64_t AppKeyWindow(const std::string& key);

    // The places for the apps `names` (from AppsWorthShowing): one per open
    // window of each, or one for an app with none.
    std::vector<std::string> AppPlaceKeys(const std::vector<std::string>& names, const std::vector<RunningApp>& apps,
        const std::vector<OpenWindow>& windows);

    // The apps that hold or earn a place, for AssignSlots: those already in
    // `slots` (by app name) while they still run, then new ones of at least 20 MB or 1%
    // of a core, biggest first. Once in, an app stays until it exits, so
    // places do not flicker around the threshold.
    std::vector<std::string> AppsWorthShowing(const std::vector<RunningApp>& apps, const std::vector<std::string>& slots);

    // How many columns the apps in their places fill.
    size_t AppColumnsUsed(const std::vector<LandApp>& apps);

    // Where the app in `slot` stands.
    Vec3 AppPlace(const District& district, size_t slot);

    // The x of the gutter app wires run along, just right of the app row.
    float AppWireGutterX(const District& district);

    // A building per app window in a block to the right of the pad: as
    // tall as its app's memory (MemoryHeight), hotter with CPU, the window's
    // title on the floor in front (the app's name without one), and a thin
    // cap on top lit for the focused window, dim when minimized. A terminal
    // whose sessions all run one command wears that command's icon, and an
    // AppImage the icon from its mount.
    struct AppIconChoice
    {
        std::string id;
        std::string file;
        std::string fallback;
    };
    AppIconChoice AppIconChoiceFor(const RunningApp& app);

    // Clicking a building focuses its window, or the app's latest. Each place
    // stands still while others come and go.
    void BuildApps(const District& district, const std::vector<LandApp>& apps, const std::vector<OpenWindow>& windows, bool dark,
        LandGeometry& out);
}
