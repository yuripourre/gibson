#include "AppIcons.h"

#include <gtest/gtest.h>

namespace Gibson
{
    namespace
    {
        std::string Choose(const std::string& id, const std::string& file, const std::string& fallback, const std::map<std::string, std::string>& icons)
        {
            return ChooseAppIcon(
                id, file, fallback, icons, [](const std::string& desktopId) { return desktopId == "org.gnome.Terminal" ? "/theme/terminal.png" : ""; },
                [](const std::string& path) { return path == "/set/claude.png" || path == "/tmp/cursor.png" || path == "/theme/terminal.png"; });
        }
    }

    TEST(ChooseAppIcon, AConfiguredPictureWins)
    {
        const std::map<std::string, std::string> icons{{"claude", "/set/claude.png"}, {"cursor", "/missing.png"}};
        EXPECT_EQ(Choose("claude", "", "org.gnome.Terminal", icons), "/set/claude.png");
        // A missing configured file is skipped, then the picture found beside the process.
        EXPECT_EQ(Choose("cursor", "/tmp/cursor.png", "", icons), "/tmp/cursor.png");
    }

    TEST(ChooseAppIcon, FallsBackToTheTerminalWhenTheCommandHasNone)
    {
        EXPECT_EQ(Choose("claude", "", "org.gnome.Terminal", {}), "/theme/terminal.png");
        EXPECT_TRUE(Choose("claude", "", "", {}).empty());
    }
}
