#pragma once

// The tmux sessions of commands Gibson runs, as the page lists and attaches them.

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

    // Only sessions Gibson made ("gibson-cmd-...") with plain characters may be attached.
    bool IsGibsonSession(std::string_view name);

    // `tmux -L gibson list-sessions -F ...` and its output parsed.
    std::vector<std::string> ListSessionsArgv();
    std::vector<TmuxSession> ParseSessions(std::string_view output);

    // `tmux -L gibson attach -t =<name>`.
    std::vector<std::string> AttachArgv(const std::string& name);
    // The name of a shell the page starts: ours ("gibson-cmd-web-..."), so it is listed and attachable.
    std::string NewShellSessionName(int64_t microseconds);
    // `tmux -L gibson new-session -d` running `shell` as a login shell in `directory`.
    std::vector<std::string> NewShellArgv(const std::string& name, const std::string& shell, const std::string& directory);
    // Makes the session follow the window that was used last, so a phone attaching does
    // not shrink the terminal on the desktop for good.
    std::vector<std::string> WindowSizeArgv();
}
