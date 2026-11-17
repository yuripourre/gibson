#include "GenCli.h"

#include <glib.h>

#include <algorithm>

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
        else if (args[0] == "run")
        {
            line.verb = GenCommandLine::Verb::Run;
        }
        else
        {
            error = "unknown command: " + args[0];
            return std::nullopt;
        }
        const bool peers = line.verb == GenCommandLine::Verb::Peers;
        const bool run = line.verb == GenCommandLine::Verb::Run;
        for (size_t i = 1; i < args.size(); ++i)
        {
            const std::string& option = args[i];
            if (option == "--json" && (peers || line.verb == GenCommandLine::Verb::Status))
            {
                line.json = true;
                continue;
            }
            const bool takesValue = (option == "--peer" && !peers) || (run && (option == "--spec" || option == "--input" || option == "--out" || option == "--label"));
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
            else if (option == "--out")
            {
                line.out = value;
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
        return line;
    }

    std::string GenUsage()
    {
        return "usage: gibson-gen peers [--json]\n"
               "       gibson-gen caps --peer <name>\n"
               "       gibson-gen status --peer <name> [--json]\n"
               "       gibson-gen run --peer <name> --spec spec.json [--input file]... --out <dir> [--label text]\n"
               "\n"
               "Runs asset generation jobs on a paired computer that has generate=true and a gen-command in its\n"
               "gibson.conf. <name> is a computer's name or the start of its fingerprint. `run` exits with the\n"
               "worker's exit code, or 70 when the job could not run; Ctrl+C cancels the job there. `status`\n"
               "says what that computer's job is doing (its worker's PROGRESS lines), from any paired computer.\n";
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
