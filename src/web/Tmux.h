#pragma once

// The tmux sessions of commands Gibson runs, as the page lists and reads them.

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace Gibson
{
    struct TmuxSession
    {
        std::string name;
        long created{};
        int attached{};
        // What runs in it now (the pane's command) and where (its folder).
        std::string command;
        std::string path;
    };

    // Only sessions Gibson made ("gibson-cmd-...") with plain characters may be read.
    bool IsGibsonSession(std::string_view name);

    // `tmux -L gibson list-sessions -F ...` and its output parsed.
    std::vector<std::string> ListSessionsArgv();
    std::vector<TmuxSession> ParseSessions(std::string_view output);

    // `tmux -L gibson capture-pane -p` of the session: its text, with some scrollback.
    std::vector<std::string> CapturePaneArgv(const std::string& name);
}
