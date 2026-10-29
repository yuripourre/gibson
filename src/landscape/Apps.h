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

    // An app in its place: quantized for drawing, exact for its hover card.
    // No name means the place is free.
    struct LandApp
    {
        std::string name;
        float height{};
        float load{};
        RunningApp exact;
    };

    // The apps that hold or earn a place, for AssignSlots: those already in
    // `slots` while they still run, then new ones of at least 20 MB or 1%
    // of a core, biggest first. Once in, an app stays until it exits, so
    // places do not flicker around the threshold.
    std::vector<std::string> AppsWorthShowing(const std::vector<RunningApp>& apps, const std::vector<std::string>& slots);

    // Where the app in `slot` stands.
    Vec3 AppPlace(const District& district, size_t slot);

    // Window panes shown above one app's building, at most.
    constexpr size_t MaxPanes = 4;

    // A building per app in two rows to the right of the obelisk: as tall as
    // its memory (MemoryHeight), hotter with CPU, its name on the floor in
    // front, and a thin pane stacked above it for each of its open `windows`
    // (lit for the focused one, dim when minimized). Clicking a pane focuses
    // its window; clicking the building focuses the app's latest window.
    // Each place stands still while others come and go.
    void BuildApps(const District& district, const std::vector<LandApp>& apps, const std::vector<OpenWindow>& windows, bool dark,
        LandGeometry& out);
}
