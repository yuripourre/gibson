#pragma once

// On Windows, what the GNOME extension does for ShellBridge, done here: the
// open windows (most recently used first), focusing a window or an app, and
// clearing the desktop. Main thread only.

#include "OpenWindows.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace Gibson::WinShell
{
    std::vector<OpenWindow> OpenWindows();
    void FocusWindow(uint64_t id);
    // A window of that app, or the app started when none is open.
    void FocusApp(const std::string& appId);
    // Minimizes this virtual desktop's windows, like clicking a wallpaper.
    void ShowDesktop();

    // Calls `changed` (150 ms after a burst) when windows open, close,
    // change title, focus or state. Returns an id for StopWatching.
    int WatchWindows(std::function<void()> changed);
    void StopWatching(int id);
}
