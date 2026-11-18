#pragma once

// Which top-level windows count, decided from facts read about each one. On
// Windows nobody answers "the open windows" or "is the desktop covered" the
// way GNOME Shell does for the extension, so Gibson reads every window
// (src/system/win/TopWindows) and decides here. Kept free of Win32 so the
// rules are tested everywhere.

#include <string>
#include <string_view>

namespace Gibson
{
    // A rectangle in screen pixels, right and bottom exclusive.
    struct Box
    {
        long left{}, top{}, right{}, bottom{};
    };

    // `outer` covers all of `inner`.
    bool Contains(const Box& outer, const Box& inner);

    struct WindowFacts
    {
        bool visible{};
        bool minimized{};
        bool maximized{};
        // WS_EX_TOOLWINDOW, WS_EX_APPWINDOW, WS_EX_NOACTIVATE, WS_EX_TRANSPARENT.
        bool toolWindow{};
        bool appWindow{};
        bool noActivate{};
        bool transparent{};
        // WS_MINIMIZEBOX.
        bool canMinimize{};
        // Alt-Tab's own walk (from the root owner through its last active
        // popups) ends at this window: it stands for its group.
        bool altTabRoot{};
        // Hidden by DWM; `cloakedByShell` when the shell did it (another
        // virtual desktop, or a suspended store app), not the app itself.
        bool cloaked{};
        bool cloakedByShell{};
        // Cloaked because it lives on another virtual desktop.
        bool onOtherDesktop{};
        bool ownProcess{};
        bool emptyTitle{};
        std::string className;
        // Where it is drawn (DWM's frame bounds, without the invisible borders).
        Box frame;
        // Most of it is on the primary monitor.
        bool onPrimary{};
    };

    // The shell's own windows (desktop, taskbar, Start, Task View, ...).
    bool IsShellClass(std::string_view className);

    // Would Alt-Tab show it on this virtual desktop.
    bool ListedLikeAltTab(const WindowFacts& window);
    // The windows GNOME lists as open: Alt-Tab's, plus those on other virtual desktops.
    bool ListedAsOpen(const WindowFacts& window);
    // It hides the primary monitor: maximized there, or covering all of it (fullscreen).
    bool CoversPrimary(const WindowFacts& window, const Box& primary);
    // What clicking the bare floor minimizes, like clicking a wallpaper.
    bool ShowDesktopMinimizes(const WindowFacts& window);

    // An app's id from its program: the file name without ".exe"
    // ("C:\Program Files\Mozilla Firefox\firefox.exe" → "firefox"). The app
    // buildings and the open windows both take it from here, so they match.
    std::string AppIdFromExePath(std::string_view path);
}
