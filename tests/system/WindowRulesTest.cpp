#include "WindowRules.h"

#include <gtest/gtest.h>

namespace Gibson
{
    namespace
    {
        constexpr Box Primary{0, 0, 1920, 1080};

        // An ordinary app window: visible, titled, alone in its group, on the primary.
        WindowFacts AppWindow()
        {
            WindowFacts window;
            window.visible = true;
            window.canMinimize = true;
            window.altTabRoot = true;
            window.className = "Chrome_WidgetWin_1";
            window.frame = {100, 100, 900, 700};
            window.onPrimary = true;
            return window;
        }
    }

    TEST(WindowRules, ListsAnOrdinaryWindow)
    {
        EXPECT_TRUE(ListedLikeAltTab(AppWindow()));
        EXPECT_TRUE(ListedAsOpen(AppWindow()));
    }

    TEST(WindowRules, LeavesOutHiddenUntitledAndOwnWindows)
    {
        WindowFacts hidden = AppWindow();
        hidden.visible = false;
        EXPECT_FALSE(ListedLikeAltTab(hidden));
        WindowFacts untitled = AppWindow();
        untitled.emptyTitle = true;
        EXPECT_FALSE(ListedLikeAltTab(untitled));
        WindowFacts own = AppWindow();
        own.ownProcess = true;
        EXPECT_FALSE(ListedLikeAltTab(own));
    }

    TEST(WindowRules, ToolWindowsOnlyWithATaskbarButton)
    {
        WindowFacts tool = AppWindow();
        tool.toolWindow = true;
        EXPECT_FALSE(ListedLikeAltTab(tool));
        tool.appWindow = true;
        EXPECT_TRUE(ListedLikeAltTab(tool));

        WindowFacts overlay = AppWindow();
        overlay.noActivate = true;
        EXPECT_FALSE(ListedLikeAltTab(overlay));
    }

    TEST(WindowRules, AnOwnedPopupStandsForItsGroupOnlyWhenAltTabSaysSo)
    {
        WindowFacts popup = AppWindow();
        popup.altTabRoot = false;
        EXPECT_FALSE(ListedLikeAltTab(popup));
        popup.appWindow = true;
        EXPECT_TRUE(ListedLikeAltTab(popup));
    }

    TEST(WindowRules, LeavesOutTheShell)
    {
        for (const char* shell : {"Progman", "WorkerW", "Shell_TrayWnd", "Windows.UI.Core.CoreWindow", "MultitaskingViewFrame"})
        {
            WindowFacts window = AppWindow();
            window.className = shell;
            EXPECT_TRUE(IsShellClass(shell)) << shell;
            EXPECT_FALSE(ListedLikeAltTab(window)) << shell;
            EXPECT_FALSE(CoversPrimary(window, Primary)) << shell;
        }
        EXPECT_FALSE(IsShellClass("ApplicationFrameWindow"));
    }

    TEST(WindowRules, OpenWindowsIncludeOtherVirtualDesktops)
    {
        WindowFacts elsewhere = AppWindow();
        elsewhere.cloaked = true;
        elsewhere.cloakedByShell = true;
        elsewhere.onOtherDesktop = true;
        EXPECT_FALSE(ListedLikeAltTab(elsewhere));
        EXPECT_TRUE(ListedAsOpen(elsewhere));

        // Cloaked by the app itself, or a store app with nothing in it.
        WindowFacts byApp = AppWindow();
        byApp.cloaked = true;
        EXPECT_FALSE(ListedAsOpen(byApp));
        WindowFacts suspended = elsewhere;
        suspended.onOtherDesktop = false;
        EXPECT_FALSE(ListedAsOpen(suspended));
    }

    TEST(WindowRules, MaximizedOnThePrimaryCovers)
    {
        WindowFacts maximized = AppWindow();
        maximized.maximized = true;
        EXPECT_TRUE(CoversPrimary(maximized, Primary));
        maximized.onPrimary = false;
        EXPECT_FALSE(CoversPrimary(maximized, Primary));
    }

    TEST(WindowRules, FullscreenCoversEvenWithoutATitle)
    {
        WindowFacts video = AppWindow();
        video.frame = Primary;
        video.emptyTitle = true;
        video.altTabRoot = false;
        EXPECT_TRUE(CoversPrimary(video, Primary));
        // Bigger than the monitor, as some games are.
        video.frame = {-8, -8, 1928, 1088};
        EXPECT_TRUE(CoversPrimary(video, Primary));
    }

    TEST(WindowRules, SnappedMinimizedCloakedAndOverlaysDoNotCover)
    {
        WindowFacts snapped = AppWindow();
        snapped.frame = {0, 0, 960, 1080};
        EXPECT_FALSE(CoversPrimary(snapped, Primary));

        WindowFacts minimized = AppWindow();
        minimized.maximized = true;
        minimized.minimized = true;
        EXPECT_FALSE(CoversPrimary(minimized, Primary));

        WindowFacts cloaked = AppWindow();
        cloaked.maximized = true;
        cloaked.cloaked = true;
        EXPECT_FALSE(CoversPrimary(cloaked, Primary));

        WindowFacts overlay = AppWindow();
        overlay.frame = Primary;
        overlay.transparent = true;
        EXPECT_FALSE(CoversPrimary(overlay, Primary));
        overlay.transparent = false;
        overlay.toolWindow = true;
        EXPECT_FALSE(CoversPrimary(overlay, Primary));
    }

    TEST(WindowRules, ShowDesktopMinimizesWhatCanBe)
    {
        EXPECT_TRUE(ShowDesktopMinimizes(AppWindow()));
        WindowFacts fixed = AppWindow();
        fixed.canMinimize = false;
        EXPECT_FALSE(ShowDesktopMinimizes(fixed));
        WindowFacts already = AppWindow();
        already.minimized = true;
        EXPECT_FALSE(ShowDesktopMinimizes(already));
        WindowFacts elsewhere = AppWindow();
        elsewhere.cloaked = true;
        elsewhere.cloakedByShell = true;
        elsewhere.onOtherDesktop = true;
        EXPECT_FALSE(ShowDesktopMinimizes(elsewhere));
    }

    TEST(AppIdFromExePath, IsTheProgramsName)
    {
        EXPECT_EQ(AppIdFromExePath("C:\\Program Files\\Mozilla Firefox\\firefox.exe"), "firefox");
        EXPECT_EQ(AppIdFromExePath("C:\\Users\\me\\AppData\\Local\\Programs\\Microsoft VS Code\\Code.EXE"), "Code");
        EXPECT_EQ(AppIdFromExePath("C:/msys64/ucrt64/bin/gibson-desktop.exe"), "gibson-desktop");
        EXPECT_EQ(AppIdFromExePath("notepad"), "notepad");
        EXPECT_EQ(AppIdFromExePath(".exe"), ".exe");
        EXPECT_EQ(AppIdFromExePath("C:\\tools\\my.exe.tool"), "my.exe.tool");
    }

    TEST(Contains, NeedsEveryEdge)
    {
        EXPECT_TRUE(Contains(Primary, Primary));
        EXPECT_FALSE(Contains({0, 0, 1920, 1079}, Primary));
        EXPECT_FALSE(Contains({1, 0, 1920, 1080}, Primary));
    }
}
