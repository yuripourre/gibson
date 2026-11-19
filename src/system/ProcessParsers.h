#pragma once

// The foreground command of a terminal, an AppImage's icon and user names,
// from the process files a probe reads.

#include <string>
#include <string_view>
#include <vector>

namespace Gibson
{
    // One process: its pid, `/proc/pid/comm` and `/proc/pid/stat`.
    struct ProcessStat
    {
        std::string pid;
        std::string comm;
        std::string stat;
    };

    // The command in the foreground of a terminal: the leader of the tty's
    // foreground process group. Empty when that leader is a shell, or when
    // the group cannot be seen.
    std::string ForegroundCommand(const std::vector<ProcessStat>& processes);

    // ppid from a `/proc/pid/stat` line, or empty when it cannot be read.
    std::string Ppid(std::string_view stat);

    // The name of user `uid` in `passwd` (/etc/passwd), or empty when it is not there.
    std::string UserName(std::string_view passwd, unsigned uid);

    // `.DirIcon` of the AppImage whose executable is mounted at
    // `/tmp/.mount_NameXXXX/...`. Empty when `exe` is not inside one.
    std::string AppImageDirIcon(std::string_view exe);
}
