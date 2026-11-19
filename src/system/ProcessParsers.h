#pragma once

// The foreground command of a terminal, an AppImage's icon and user names,
// from the process files a probe reads.

#include "SystemMonitor.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Gibson
{
    // One process: its pid, `/proc/pid/comm` and `/proc/pid/stat`, and where
    // `/proc/pid/exe` leads (for a program named only by its version).
    struct ProcessStat
    {
        std::string pid;
        std::string comm;
        std::string stat;
        std::string exe{};
    };

    // The command in the foreground of a terminal: the leader of the tty's
    // foreground process group. Empty when that leader is a shell, or when
    // the group cannot be seen. Named as ProcessName does ("claude", not "2.1.328").
    std::string ForegroundCommand(const std::vector<ProcessStat>& processes);

    // ppid from a `/proc/pid/stat` line, or empty when it cannot be read.
    std::string Ppid(std::string_view stat);

    // What to call a process: its `comm`, unless that is only a version
    // ("2.1.328", a program installed as versions/2.1.328), when it is the
    // folder in `exe` (/proc/pid/exe) that holds the versions ("claude").
    std::string ProcessName(std::string_view comm, std::string_view exe);

    // The name of user `uid` in `passwd` (/etc/passwd), or empty when it is not there.
    std::string UserName(std::string_view passwd, unsigned uid);

    // The session in a Claude Code session file (~/.claude/sessions/<pid>.json,
    // one JSON object), for the process whose `/proc/pid/stat` is `stat`.
    // Nullopt when it is not one, or when it is about an earlier process
    // that had the same pid (its procStart is not this one's start time).
    std::optional<ClaudeSession> ParseClaudeSession(std::string_view json, std::string_view stat);

    // `.DirIcon` of the AppImage whose executable is mounted at
    // `/tmp/.mount_NameXXXX/...`. Empty when `exe` is not inside one.
    std::string AppImageDirIcon(std::string_view exe);
}
