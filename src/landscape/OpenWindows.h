#pragma once

// The windows open on the desktop, as GNOME Shell reports them.

#include <cstdint>
#include <string>
#include <vector>

namespace Gibson
{
    struct OpenWindow
    {
        // The shell's id for it, to ask for focus.
        uint64_t id{};
        std::string title;
        // Its app's desktop id ("org.gnome.Software"), matching RunningApp::desktopId.
        std::string appId;
        bool focused{};
        bool minimized{};
    };

    // `windows` (most recently used first) that belong to the app `appId`,
    // given in full or as the last part of the window's ("firefox" for
    // "org.mozilla.firefox").
    std::vector<const OpenWindow*> WindowsOf(const std::vector<OpenWindow>& windows, const std::string& appId);
}
