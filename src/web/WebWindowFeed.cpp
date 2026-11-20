#include "WebWindowFeed.h"

#include <glib.h>

namespace Gibson
{
    bool IsTerminalApp(std::string_view appId)
    {
        const std::string text{appId};
        g_autofree gchar* folded = g_ascii_strdown(text.c_str(), -1);
        const std::string lower = folded;
        for (const char* name : {"ptyxis", "terminal", "kgx", "konsole", "xterm", "alacritty", "kitty", "wezterm", "tilix", "terminator",
                 "foot", "urxvt", "rxvt", "terminology", "xfce4-terminal", "blackbox", "console"})
        {
            if (lower.find(name) != std::string::npos)
            {
                return true;
            }
        }
        return false;
    }
}
