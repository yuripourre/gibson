#pragma once

// gibson-exec's command line, as pure functions:
//
//   gibson-exec peers [--json]
//   gibson-exec --peer <name> [--cwd <dir>] [--tty | --no-tty] [--] <command> [args...]
//   gibson-exec --peer <name> [--cwd <dir>]            (their interactive shell)
//
// The command is a shell command line there: the arguments are joined with
// spaces, the way ssh does, so quote what must stay together ("ls 'a b'").
// It needs `remote-commands=true` on the other computer.

#include <optional>
#include <string>
#include <vector>

namespace Gibson
{
    // The command could not be run (not paired, offline, refused, connection lost);
    // otherwise gibson-exec exits with the command's own code.
    constexpr int ExecCannotRun = 70;
    constexpr int ExecUsageStatus = 64;

    struct ExecCommandLine
    {
        enum class Verb
        {
            Peers,
            Run,
            Help,
        };
        Verb verb{Verb::Help};
        bool json{};
        std::string peer;
        // Empty: their home folder.
        std::string cwd;
        // Empty: their interactive shell.
        std::string command;
        // Unset: a terminal when standard input is one.
        std::optional<bool> tty;
    };

    // `args` without the program name. Nullopt (and `error`) when it does not make sense.
    std::optional<ExecCommandLine> ParseExecCommandLine(const std::vector<std::string>& args, std::string& error);
    std::string ExecUsage();
}
