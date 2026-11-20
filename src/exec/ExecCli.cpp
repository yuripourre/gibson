#include "ExecCli.h"

namespace Gibson
{
    std::optional<ExecCommandLine> ParseExecCommandLine(const std::vector<std::string>& args, std::string& error)
    {
        ExecCommandLine line;
        if (args.empty())
        {
            error = "no computer given";
            return std::nullopt;
        }
        size_t i = 0;
        if (args[0] == "help" || args[0] == "--help" || args[0] == "-h")
        {
            line.verb = ExecCommandLine::Verb::Help;
            return line;
        }
        if (args[0] == "peers")
        {
            line.verb = ExecCommandLine::Verb::Peers;
            for (i = 1; i < args.size(); ++i)
            {
                if (args[i] != "--json")
                {
                    error = "unknown option " + args[i];
                    return std::nullopt;
                }
                line.json = true;
            }
            return line;
        }

        line.verb = ExecCommandLine::Verb::Run;
        for (; i < args.size(); ++i)
        {
            const std::string& arg = args[i];
            if (arg == "--")
            {
                ++i;
                break;
            }
            if (arg == "--peer" || arg == "--cwd")
            {
                if (i + 1 >= args.size())
                {
                    error = arg + " needs a value";
                    return std::nullopt;
                }
                (arg == "--peer" ? line.peer : line.cwd) = args[++i];
            }
            else if (arg == "--tty" || arg == "-t")
            {
                line.tty = true;
            }
            else if (arg == "--no-tty" || arg == "-T")
            {
                line.tty = false;
            }
            else if (!arg.empty() && arg[0] == '-')
            {
                error = "unknown option " + arg;
                return std::nullopt;
            }
            else
            {
                // The first word that is not an option starts the command.
                break;
            }
        }
        for (; i < args.size(); ++i)
        {
            if (!line.command.empty())
            {
                line.command += ' ';
            }
            line.command += args[i];
        }
        if (line.peer.empty())
        {
            error = "--peer is needed";
            return std::nullopt;
        }
        return line;
    }

    std::string ExecUsage()
    {
        return "usage: gibson-exec peers [--json]\n"
               "       gibson-exec --peer <name> [--cwd <dir>] [-t | -T] [--] <command> [args...]\n"
               "       gibson-exec --peer <name>               (their interactive shell)\n"
               "\n"
               "Runs a command on a paired computer that has remote-commands=true, and exits with\n"
               "the command's own status (70: it could not be run). The arguments are joined with\n"
               "spaces into one shell command line there, so quote what must stay together.\n"
               "-t forces a terminal (the default when standard input is one), -T never uses one.\n";
    }
}
