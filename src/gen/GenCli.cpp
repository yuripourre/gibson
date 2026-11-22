#include "GenCli.h"

#include "Generation.h"

#include <glib.h>

#include <algorithm>
#include <cstdlib>
#include <iterator>
#include <utility>

namespace Gibson
{
    namespace
    {
        constexpr const char* SpecExtension = ".json";

        bool SameIgnoringCase(const std::string& a, const std::string& b)
        {
            g_autofree char* left = g_utf8_casefold(a.c_str(), static_cast<gssize>(a.size()));
            g_autofree char* right = g_utf8_casefold(b.c_str(), static_cast<gssize>(b.size()));
            return g_strcmp0(left, right) == 0;
        }

        // The user part of a "user on host" device name (DeviceName), or the
        // whole name when it has no host.
        std::string ShortName(const std::string& name)
        {
            const size_t on = name.rfind(" on ");
            return on == std::string::npos || on == 0 ? name : name.substr(0, on);
        }

        // The one peer `matches` picks, or null; `several` when more than one does.
        template <typename Match>
        const ApiPeer* Only(const std::vector<ApiPeer>& peers, Match&& matches, bool& several)
        {
            const ApiPeer* found = nullptr;
            for (const ApiPeer& peer : peers)
            {
                if (matches(peer))
                {
                    if (found)
                    {
                        several = true;
                        return nullptr;
                    }
                    found = &peer;
                }
            }
            return found;
        }
    }

    std::optional<GenCommandLine> ParseGenCommandLine(const std::vector<std::string>& args, std::string& error)
    {
        GenCommandLine line;
        if (args.empty() || args[0] == "--help" || args[0] == "-h" || args[0] == "help")
        {
            line.verb = GenCommandLine::Verb::Help;
            return line;
        }
        if (args[0] == "peers")
        {
            line.verb = GenCommandLine::Verb::Peers;
        }
        else if (args[0] == "caps")
        {
            line.verb = GenCommandLine::Verb::Caps;
        }
        else if (args[0] == "status")
        {
            line.verb = GenCommandLine::Verb::Status;
        }
        else
        {
            static const std::pair<const char*, GenCommandLine::Verb> More[] = {{"run", GenCommandLine::Verb::Run},
                {"start", GenCommandLine::Verb::Start}, {"jobs", GenCommandLine::Verb::Jobs}, {"attach", GenCommandLine::Verb::Attach},
                {"fetch", GenCommandLine::Verb::Fetch}, {"cancel", GenCommandLine::Verb::Cancel}, {"remove", GenCommandLine::Verb::Remove}};
            const auto found = std::find_if(std::begin(More), std::end(More), [&](const auto& verb) { return args[0] == verb.first; });
            if (found == std::end(More))
            {
                error = "unknown command: " + args[0];
                return std::nullopt;
            }
            line.verb = found->second;
        }
        using Verb = GenCommandLine::Verb;
        const Verb verb = line.verb;
        const bool peers = verb == Verb::Peers;
        const bool run = verb == Verb::Run;
        const bool start = verb == Verb::Start;
        const bool fetch = verb == Verb::Fetch;
        const bool takesId = verb == Verb::Attach || fetch || verb == Verb::Cancel || verb == Verb::Remove;
        for (size_t i = 1; i < args.size(); ++i)
        {
            const std::string& option = args[i];
            if (option == "--json" && (peers || verb == Verb::Status || verb == Verb::Jobs))
            {
                line.json = true;
                continue;
            }
            if (option == "--keep" && fetch)
            {
                line.keep = true;
                continue;
            }
            if (takesId && option.rfind("-", 0) != 0)
            {
                if (!line.id.empty())
                {
                    error = "unexpected " + option;
                    return std::nullopt;
                }
                if (!ValidGenJobId(option))
                {
                    error = option + " is not a job id (gibson-gen jobs lists them)";
                    return std::nullopt;
                }
                line.id = option;
                continue;
            }
            const bool takesValue = (option == "--peer" && !peers) ||
                                    ((run || start) && (option == "--spec" || option == "--input" || option == "--label" || option == "--needs")) ||
                                    ((run || fetch) && option == "--out") || (verb == Verb::Attach && option == "--from");
            if (!takesValue)
            {
                error = "unexpected " + option;
                return std::nullopt;
            }
            if (i + 1 >= args.size() || args[i + 1].empty())
            {
                error = option + " needs a value";
                return std::nullopt;
            }
            const std::string& value = args[++i];
            if (option == "--peer")
            {
                line.peer = value;
            }
            else if (option == "--spec")
            {
                line.spec = value;
            }
            else if (option == "--input")
            {
                line.inputs.push_back(value);
            }
            else if (option == "--needs")
            {
                // One name each time, or several with commas.
                const std::optional<std::vector<std::string>> needs = ParseGenNeeds(value);
                if (!needs || needs->empty())
                {
                    error = "--needs takes resource names (1-32 of a-z, 0-9, dot, dash, underscore), such as gpu or cpu";
                    return std::nullopt;
                }
                line.needs = MergeGenNeeds(line.needs, *needs);
                if (line.needs.size() > MaxGenNeeds)
                {
                    error = "a job may need " + std::to_string(MaxGenNeeds) + " resources at most";
                    return std::nullopt;
                }
            }
            else if (option == "--out")
            {
                line.out = value;
            }
            else if (option == "--from")
            {
                char* end = nullptr;
                const unsigned long long from = std::strtoull(value.c_str(), &end, 10);
                if (!g_ascii_isdigit(value[0]) || *end != '\0')
                {
                    error = "--from needs a line number";
                    return std::nullopt;
                }
                line.from = from;
            }
            else
            {
                line.label = value;
            }
        }
        if (!peers && line.peer.empty())
        {
            error = "--peer is needed";
            return std::nullopt;
        }
        if (run && (line.spec.empty() || line.out.empty()))
        {
            error = "run needs --spec and --out";
            return std::nullopt;
        }
        if (start && line.spec.empty())
        {
            error = "start needs --spec";
            return std::nullopt;
        }
        if (takesId && line.id.empty())
        {
            error = args[0] + " needs a job id (gibson-gen jobs lists them)";
            return std::nullopt;
        }
        if (fetch && line.out.empty())
        {
            error = "fetch needs --out";
            return std::nullopt;
        }
        return line;
    }

    std::string GenUsage()
    {
        return "usage: gibson-gen peers [--json]\n"
               "       gibson-gen caps --peer <name>\n"
               "       gibson-gen status --peer <name> [--json]\n"
               "       gibson-gen run --peer <name> --spec spec.json [--input file]... --out <dir> [--label text] [--needs resource]...\n"
               "       gibson-gen start --peer <name> --spec spec.json [--input file]... [--label text] [--needs resource]...\n"
               "       gibson-gen jobs --peer <name> [--json]\n"
               "       gibson-gen attach --peer <name> <id> [--from N]\n"
               "       gibson-gen fetch --peer <name> <id> --out <dir> [--keep]\n"
               "       gibson-gen cancel --peer <name> <id>\n"
               "       gibson-gen remove --peer <name> <id>\n"
               "\n"
               "Runs asset generation jobs on a paired computer that has generate=true and a gen-command in its\n"
               "gibson.conf. <name> is a computer's name (or its user part) or the start of its fingerprint. `run` exits with the\n"
               "worker's exit code, or 70 when the job could not run; Ctrl+C cancels the job there. `status`\n"
               "says what that computer's jobs are doing (their workers' PROGRESS lines), from any paired computer.\n"
               "\n"
               "A computer may run several jobs at once (gen-jobs and [gen-resources] in its gibson.conf). --needs\n"
               "says what a job takes there, one slot of each (repeatable: --needs gpu --needs cpu; also the spec's\n"
               "\"needs\"); a job that names nothing needs cpu. `caps` and `status --json` show the limits and what\n"
               "is free now under \"slots\". An older Gibson there runs one job at a time and ignores --needs.\n"
               "\n"
               "`start` sends a detached job and prints its id: it runs there even when this computer goes away\n"
               "or that computer's Gibson restarts, waits its turn behind other jobs, and its files stay there\n"
               "until fetched. `jobs` lists them; `attach` follows one's log from line N (Ctrl+C only stops\n"
               "following) and exits with its exit code when it ends; `fetch` writes its files into --out, exits\n"
               "with its exit code and removes it there (unless --keep); `cancel` stops it (its files stay);\n"
               "`remove` drops one that has ended. Any paired computer may do these to any job.\n";
    }

    const ApiPeer* FindPeer(const std::vector<ApiPeer>& peers, const std::string& query, std::string& error)
    {
        bool several = false;
        if (const ApiPeer* exact = Only(peers, [&](const ApiPeer& peer) { return peer.name == query; }, several))
        {
            return exact;
        }
        if (!several)
        {
            if (const ApiPeer* named = Only(peers, [&](const ApiPeer& peer) { return SameIgnoringCase(peer.name, query); }, several))
            {
                return named;
            }
        }
        if (!several)
        {
            if (const ApiPeer* user = Only(peers, [&](const ApiPeer& peer) { return SameIgnoringCase(ShortName(peer.name), query); }, several))
            {
                return user;
            }
        }
        if (!several && query.size() >= MinFingerprintPrefix)
        {
            if (const ApiPeer* printed = Only(peers, [&](const ApiPeer& peer) { return peer.fingerprint.rfind(query, 0) == 0; }, several))
            {
                return printed;
            }
        }
        error = several ? "More than one paired computer is \"" + query + "\"; use more of its fingerprint."
                        : "No paired computer is called \"" + query + "\" (gibson-gen peers lists them).";
        return nullptr;
    }

    std::string PeersTable(const std::vector<ApiPeer>& peers)
    {
        size_t width = 4;
        for (const ApiPeer& peer : peers)
        {
            width = std::max(width, peer.name.size());
        }
        std::string table;
        for (const ApiPeer& peer : peers)
        {
            std::string name = peer.name;
            name.resize(width, ' ');
            const std::string where = peer.address.empty() ? "-" : peer.address + ":" + std::to_string(peer.port);
            table += name + "  " + peer.fingerprint + "  " + (peer.online ? "online " : "offline") + "  " + where + "\n";
        }
        return table;
    }

    std::string PeersJson(const std::vector<ApiPeer>& peers)
    {
        std::string json = "[";
        for (size_t i = 0; i < peers.size(); ++i)
        {
            json += (i == 0 ? "\n  " : ",\n  ") + EncodeApiPeer(peers[i]);
        }
        return json + (peers.empty() ? "]\n" : "\n]\n");
    }

    std::string DefaultGenLabel(const std::string& specPath)
    {
        g_autofree char* base = g_path_get_basename(specPath.c_str());
        std::string label = base;
        const std::string extension = SpecExtension;
        if (label.size() > extension.size() && label.compare(label.size() - extension.size(), extension.size(), extension) == 0)
        {
            label.resize(label.size() - extension.size());
        }
        return label;
    }
}
