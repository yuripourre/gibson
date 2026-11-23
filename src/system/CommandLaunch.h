#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Gibson
{
    // Where `systemd-run --user` scopes live: the user manager's app.slice,
    // found from the "0::" line of /proc/self/cgroup, else from the uid.
    std::string CgroupBase(std::string_view selfCgroup, unsigned uid);

    // Bash or zsh run commands (so aliases from the rc file work); anything
    // else falls back to bash, since the wrapper is POSIX shell.
    std::string ChooseShell(const char* shell);

    // The shell script a command runs as: from `directory`, recording its exit
    // code in `exitPath`, then keeping the terminal open until Enter.
    std::string CommandScript(const std::string& directory, const std::string& command, const std::string& exitPath,
        const std::string& name);

    // The private tmux server (`tmux -L`) the commands run in when they can be
    // mirrored in a browser, and the session name of the command in `unit`.
    constexpr const char* TmuxSocket = "gibson";

    // The terminal prefix (e.g. "ptyxis --") followed by systemd-run starting
    // `script` in `shell` inside its own scope `unit`. With `inTmux` the terminal
    // shows a tmux session named `unit` that runs systemd-run, so the scope (and
    // its cgroup) is still the command's own and the session can be attached
    // elsewhere. Nullopt, with `error` set, when the prefix cannot be parsed.
    std::optional<std::vector<std::string>> LaunchArgv(const std::string& terminal, const std::string& unit, const std::string& shell,
        const std::string& script, std::string& error, bool inTmux = false);

    // The terminal prefix followed by a tmux client of the session `unit` on the
    // private server: a new window for a command whose window was closed while it
    // runs on. Nullopt, with `error` set, when the prefix cannot be parsed.
    std::optional<std::vector<std::string>> ReattachArgv(const std::string& terminal, const std::string& unit, std::string& error);

    // The exit code in an exit file, once it is completely written (ends in a newline).
    std::optional<int> ParseExitCode(std::string_view text);

    // The inode in a /proc/<pid>/fd link to a socket ("socket:[1234]").
    std::optional<uint64_t> SocketInode(std::string_view linkTarget);

    // Percent of one CPU used between two cpu.stat readings (microseconds).
    double CpuPercent(uint64_t usage, uint64_t lastUsage, int64_t now, int64_t lastTime);
}
