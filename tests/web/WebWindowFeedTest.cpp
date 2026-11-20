#include "WebWindowFeed.h"

#include <gtest/gtest.h>

namespace Gibson
{
    TEST(IsTerminalApp, RecognisesTheCommonTerminals)
    {
        for (const char* app : {"org.gnome.Terminal", "org.gnome.Ptyxis", "org.gnome.Console", "org.kde.konsole", "Alacritty", "kitty", "com.mitchellh.ghostty-terminal",
                 "org.wezfurlong.wezterm", "foot", "xterm"})
        {
            EXPECT_TRUE(IsTerminalApp(app)) << app;
        }
    }

    TEST(IsTerminalApp, LeavesOtherWindowsAlone)
    {
        for (const char* app : {"org.mozilla.firefox", "org.gnome.Nautilus", "org.keepassxc.KeePassXC", "com.google.Chrome", "", "org.gnome.Software"})
        {
            EXPECT_FALSE(IsTerminalApp(app)) << app;
        }
    }
}
