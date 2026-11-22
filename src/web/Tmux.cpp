#include "Tmux.h"

#include "CommandLaunch.h"

#include <glib.h>

namespace Gibson
{
    namespace
    {
        constexpr std::string_view Prefix = "gibson-cmd-";
        constexpr size_t MaxName = 100;
    }

    bool IsGibsonSession(std::string_view name)
    {
        if (name.size() <= Prefix.size() || name.size() > MaxName || name.substr(0, Prefix.size()) != Prefix)
        {
            return false;
        }
        for (const char c : name)
        {
            if (!g_ascii_isalnum(c) && c != '-' && c != '_' && c != '.')
            {
                return false;
            }
        }
        return true;
    }

    std::vector<std::string> ListSessionsArgv()
    {
        return {"tmux", "-L", TmuxSocket, "list-sessions", "-F", "#{session_name}\t#{session_created}\t#{session_attached}\t#{pane_current_command}\t#{pane_current_path}"};
    }

    std::vector<TmuxSession> ParseSessions(std::string_view output)
    {
        std::vector<TmuxSession> sessions;
        while (!output.empty())
        {
            const size_t end = output.find('\n');
            const std::string line{output.substr(0, end)};
            output = end == std::string_view::npos ? std::string_view{} : output.substr(end + 1);
            g_auto(GStrv) fields = g_strsplit(line.c_str(), "\t", 5);
            if (g_strv_length(fields) != 5 || !IsGibsonSession(fields[0]))
            {
                continue;
            }
            sessions.push_back({fields[0], static_cast<long>(g_ascii_strtoll(fields[1], nullptr, 10)),
                static_cast<int>(g_ascii_strtoll(fields[2], nullptr, 10)), fields[3], fields[4]});
        }
        return sessions;
    }

    std::vector<std::string> AttachArgv(const std::string& name)
    {
        return {"tmux", "-L", TmuxSocket, "attach-session", "-t", "=" + name};
    }

    std::string NewShellSessionName(int64_t microseconds)
    {
        return std::string(Prefix) + "web-" + std::to_string(microseconds);
    }

    std::vector<std::string> NewShellArgv(const std::string& name, const std::string& shell, const std::string& directory)
    {
        return {"tmux", "-L", TmuxSocket, "new-session", "-d", "-s", name, "-c", directory, "--", shell, "-l"};
    }

    std::vector<std::string> WindowSizeArgv()
    {
        return {"tmux", "-L", TmuxSocket, "set-option", "-g", "window-size", "latest"};
    }
}
