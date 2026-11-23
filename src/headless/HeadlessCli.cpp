#include "HeadlessCli.h"

#include "PairQueue.h"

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
        if (verb == "status" || verb == "pending")
        {
            if (args.size() != 1)
            {
                command.error = verb + " takes no arguments.";
                return command;
            }
            command.request.verb = verb == "status" ? ControlVerb::Status : ControlVerb::Pending;
            return command;
        }
        if (verb == "accept" || verb == "decline")
        {
            if (args.size() != 2 || NormalizePairCode(args[1]).empty())
            {
                command.error = verb + " needs the code the other computer shows: gibson-headless " + verb + " 123456";
                return command;
            }
            command.request.verb = verb == "accept" ? ControlVerb::Accept : ControlVerb::Decline;
            command.request.code = NormalizePairCode(args[1]);
            return command;
        }
        command.error = "Unknown command: " + verb;
        return command;
    }

    std::string HeadlessUsage()
    {
        return "Gibson without a screen: found by the other Gibsons on the network, pairs with them, and\n"
               "runs what gibson.conf allows them (remote commands, jobs, updates, the shared folder).\n"
               "\n"
               "  gibson-headless [run]            run it (the gibson-headless systemd user service does)\n"
               "  gibson-headless status           who it is, what it allows, who it is paired with\n"
               "  gibson-headless pending          pairing requests waiting for an answer\n"
               "  gibson-headless accept <code>    pair with the computer that shows <code>\n"
               "  gibson-headless decline <code>   turn it down\n"
               "\n"
               "A pairing request waits a minute. Accept it only if the code is the one the other\n"
               "computer's screen shows. The log: journalctl --user -u gibson-headless -f\n";
    }
}
