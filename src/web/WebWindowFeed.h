#pragma once

// What the page may see of the desktop's terminal windows: a list, and the
// newest picture of one. Implemented by the app (it has the compositor); the
// server only asks. Both run on server threads, so implementations lock.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Gibson
{
    struct WebWindowInfo
    {
        uint64_t id{};
        std::string title;
        // The app's desktop id ("org.gnome.Ptyxis").
        std::string app;
    };

    // A picture as JPEG, numbered so a viewer can ask for "newer than".
    struct WebFrame
    {
        uint64_t seq{};
        std::string jpeg;
    };

    class WebWindowFeed
    {
    public:
        virtual ~WebWindowFeed() = default;
        virtual std::vector<WebWindowInfo> Windows() = 0;
        // Asking for a window also means someone is looking at it: it is captured
        // until nobody asks for a few seconds. Null while there is no picture yet.
        virtual std::optional<WebFrame> Frame(uint64_t id) = 0;
    };

    // Whether a desktop app id is a terminal emulator.
    bool IsTerminalApp(std::string_view appId);
}
