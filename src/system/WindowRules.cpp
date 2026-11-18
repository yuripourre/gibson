#include "WindowRules.h"

#include <algorithm>
#include <array>
#include <cctype>

namespace Gibson
{
    bool Contains(const Box& outer, const Box& inner)
    {
        return outer.left <= inner.left && outer.top <= inner.top && outer.right >= inner.right && outer.bottom >= inner.bottom;
    }

    bool IsShellClass(std::string_view className)
    {
        static constexpr std::array<std::string_view, 14> Shell = {
            "Progman",
            "WorkerW",
            "Shell_TrayWnd",
            "Shell_SecondaryTrayWnd",
            // Top-level CoreWindows are the shell's (Start, search, Action Center);
            // a store app's sits inside an ApplicationFrameWindow.
            "Windows.UI.Core.CoreWindow",
            "MultitaskingViewFrame",
            "XamlExplorerHostIslandWindow",
            "ForegroundStaging",
            "TaskListThumbnailWnd",
            "NotifyIconOverflowWindow",
            "TopLevelWindowForOverflowXamlIsland",
            "Windows.Internal.Shell.TabProxyWindow",
            "SysShadow",
            "EdgeUiInputTopWndClass",
        };
        return std::find(Shell.begin(), Shell.end(), className) != Shell.end();
    }

    namespace
    {
        // Not the shell, not Gibson, not an overlay that lets clicks through.
        bool AnAppsWindow(const WindowFacts& window)
        {
            if (!window.visible || window.ownProcess || window.transparent || IsShellClass(window.className))
            {
                return false;
            }
            // Tool and no-activate windows (palettes, overlays, tooltips) only
            // count when they ask for a taskbar button.
            return window.appWindow || (!window.toolWindow && !window.noActivate);
        }
    }

    bool ListedLikeAltTab(const WindowFacts& window)
    {
        if (!AnAppsWindow(window) || window.emptyTitle || window.cloaked)
        {
            return false;
        }
        return window.appWindow || window.altTabRoot;
    }

    bool ListedAsOpen(const WindowFacts& window)
    {
        if (!window.cloaked)
        {
            return ListedLikeAltTab(window);
        }
        if (!window.cloakedByShell || !window.onOtherDesktop)
        {
            return false;
        }
        WindowFacts shown = window;
        shown.cloaked = false;
        return ListedLikeAltTab(shown);
    }

    bool CoversPrimary(const WindowFacts& window, const Box& primary)
    {
        // A fullscreen video or game need not have a title, or be its group's root.
        if (!AnAppsWindow(window) || window.minimized || window.cloaked)
        {
            return false;
        }
        return (window.maximized && window.onPrimary) || Contains(window.frame, primary);
    }

    bool ShowDesktopMinimizes(const WindowFacts& window)
    {
        return ListedLikeAltTab(window) && !window.minimized && window.canMinimize;
    }

    std::string AppIdFromExePath(std::string_view path)
    {
        const size_t slash = path.find_last_of("\\/");
        std::string name{slash == std::string_view::npos ? path : path.substr(slash + 1)};
        constexpr std::string_view Exe = ".exe";
        if (name.size() > Exe.size())
        {
            const std::string_view tail = std::string_view{name}.substr(name.size() - Exe.size());
            const bool exe = std::equal(tail.begin(), tail.end(), Exe.begin(), [](char a, char b) {
                return std::tolower(static_cast<unsigned char>(a)) == b;
            });
            if (exe)
            {
                name.resize(name.size() - Exe.size());
            }
        }
        return name;
    }
}
