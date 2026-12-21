#include "HeadlessCli.h"

namespace Gibson
{
    HeadlessCommand ParseHeadlessArgs(const std::vector<std::string>& args)
    {
        HeadlessCommand command;
        if (args.empty() || (args.size() == 1 && args[0] == "run"))
        {
            command.run = true;
            return command;
        }
        const std::string& verb = args[0];
        if (verb == "-h" || verb == "--help" || verb == "help")
        {
            command.help = true;
            return command;
        }
        if (verb == "status")
        {
            if (args.size() != 1)
            {
                command.error = "status takes no arguments.";
                return command;
            }
            command.request.verb = ControlVerb::Status;
            return command;
        }
        if (verb == "pair")
        {
            if (args.size() != 2 || args[1].empty())
            {
                command.error = "pair needs the computer's name as its door shows it: gibson-headless pair studio";
                return command;
            }
            command.request.verb = ControlVerb::Pair;
            command.request.computer = args[1];
            return command;
        }
        if (verb == "jobs")
        {
            if (args.size() > 2 || (args.size() == 2 && args[1] != "--tsv"))
            {
                command.error = "jobs takes only --tsv.";
                return command;
            }
            command.request.verb = ControlVerb::Jobs;
            command.tsv = args.size() == 2;
            return command;
        }
        command.error = "Unknown command: " + verb;
        return command;
    }

    std::string HeadlessUsage()
    {
#ifdef __APPLE__
        constexpr const char* Service = "the io.github.yuripourre.gibson-headless launchd agent";
        constexpr const char* LogHint = "tail -f ~/Library/Logs/gibson-headless.log";
#else
        constexpr const char* Service = "the gibson-headless systemd user service";
        constexpr const char* LogHint = "journalctl --user -u gibson-headless -f";
#endif
        return std::string("Gibson without a screen: found by the other Gibsons on the network, reached over ssh, and\n"
                           "runs what gibson.conf allows them (remote commands, jobs, updates, the shared folder).\n"
                           "\n"
                           "  gibson-headless [run]            run it (") +
               Service +
               " does)\n"
               "  gibson-headless status           who it is, what it allows, who it is paired with\n"
               "  gibson-headless pair <computer>  log in to a computer with ssh and keep it as paired\n"
               "  gibson-headless jobs [--tsv]     the jobs running here and on the paired computers, and those waiting\n"
               "\n"
               "Other computers reach this one by logging in to it with ssh (as this user): there is no\n"
               "port or pairing code of Gibson's own. The log: " +
               LogHint + "\n";
    }
}
