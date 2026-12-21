#include "GenCli.h"

#include "Generation.h"
#include "Names.h"

#include <glib.h>

#include <algorithm>
#include <cstdlib>
#include <iterator>
#include <memory>
#include <tuple>
#include <variant>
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
        else if (args[0] == "offers")
        {
            line.verb = GenCommandLine::Verb::Offers;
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
                {"fetch", GenCommandLine::Verb::Fetch}, {"cancel", GenCommandLine::Verb::Cancel}, {"remove", GenCommandLine::Verb::Remove},
                {"stop-service", GenCommandLine::Verb::StopService}};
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
        // Commands about every paired computer, which take no --peer.
        const bool peers = verb == Verb::Peers || verb == Verb::Offers;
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
            if (verb == Verb::StopService && option.rfind("-", 0) != 0)
            {
                const std::optional<std::vector<std::string>> name = ParseGenNeeds(option);
                if (!line.service.empty() || !name || name->size() != 1)
                {
                    error = line.service.empty() ? option + " is not a service name (gibson-gen status lists them)" : "unexpected " + option;
                    return std::nullopt;
                }
                line.service = name->front();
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
                                    ((run || start) && (option == "--spec" || option == "--input" || option == "--label" || option == "--needs" || option == "--requires" ||
                                                         option == "--avoid")) ||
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
            else if (option == "--avoid")
            {
                line.avoid.push_back(value);
            }
            else if (option == "--requires")
            {
                const std::optional<std::vector<std::string>> required = ParseGenNeeds(value);
                if (!required || required->empty())
                {
                    error = "--requires takes capability names (1-32 of a-z, 0-9, dot, dash, underscore), such as comfyui-qwen-image";
                    return std::nullopt;
                }
                line.required = MergeGenNeeds(line.required, *required);
                if (line.required.size() > MaxGenRequires)
                {
                    error = "a job may require " + std::to_string(MaxGenRequires) + " capabilities at most";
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
        if (verb == Verb::StopService && line.service.empty())
        {
            error = "stop-service needs a service name (gibson-gen status lists them)";
            return std::nullopt;
        }
        return line;
    }

    std::string GenUsage()
    {
        return "usage: gibson-gen peers [--json]\n"
               "       gibson-gen offers [--json]\n"
               "       gibson-gen caps --peer <name>\n"
               "       gibson-gen status --peer <name> [--json]\n"
               "       gibson-gen run --peer <name> --spec spec.json [--input file]... --out <dir> [--label text] [--needs resource]...\n"
               "                      [--requires capability]... [--avoid <name>]...\n"
               "       gibson-gen start --peer <name> --spec spec.json [--input file]... [--label text] [--needs resource]...\n"
               "                      [--requires capability]... [--avoid <name>]...\n"
               "       gibson-gen jobs --peer <name> [--json]\n"
               "       gibson-gen attach --peer <name> <id> [--from N]\n"
               "       gibson-gen fetch --peer <name> <id> --out <dir> [--keep]\n"
               "       gibson-gen cancel --peer <name> <id>\n"
               "       gibson-gen remove --peer <name> <id>\n"
               "       gibson-gen stop-service --peer <name> <service>\n"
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
               "A computer offers capabilities ([gen-capabilities] in its gibson.conf: blender = Blender 5.3).\n"
               "--requires says what a job must find there (repeatable; also the spec's \"requires\"): it takes no\n"
               "slot, unlike --needs, and a computer that does not offer one refuses the job (exit 70). `offers`\n"
               "lists every paired computer online with its address, what it offers and its free slots now.\n"
               "\n"
               "`--peer auto` (run, start) asks every paired computer online how busy it is and sends the job to one\n"
               "that offers all it requires and where it starts now (the most room left), else to the one with the\n"
               "shortest line; it says which. A computer whose Gibson says nothing of capabilities (an older one)\n"
               "never gets a job that requires one. One that cannot take it in (offline, busy, refusing it, gone\n"
               "before all of it was sent) passes it on to the next, up to four in all. --avoid leaves a computer out.\n"
               "\n"
               "`start` sends a detached job and prints its id: it runs there even when this computer goes away\n"
               "or that computer's Gibson restarts, waits its turn behind other jobs, and its files stay there\n"
               "until fetched. `jobs` lists them; `attach` follows one's log from line N (Ctrl+C only stops\n"
               "following) and exits with its exit code when it ends; `fetch` writes its files into --out, exits\n"
               "with its exit code and removes it there (unless --keep); `cancel` stops it (its files stay);\n"
               "`remove` drops one that has ended. Any paired computer may do these to any job.\n"
               "\n"
               "A job may leave a service running there (a SERVICE line: see the README); `status` lists them while\n"
               "their ports answer, and they hold the slots they need. `stop-service` runs one's stop command there\n"
               "and exits with its exit code; the service is gone from `status` once its port stops answering.\n";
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

    namespace
    {
        // Just enough JSON for the slots: objects, numbers, strings, true, false, null.
        struct Json;
        using JsonObject = std::map<std::string, std::shared_ptr<Json>>;
        struct Json
        {
            std::variant<std::monostate, double, std::string, bool, JsonObject, std::vector<std::shared_ptr<Json>>> value;
        };

        class JsonReader
        {
        public:
            explicit JsonReader(const std::string& text)
                : m_text{text}
            {
            }

            std::shared_ptr<Json> Value(int depth = 0)
            {
                Space();
                if (m_at >= m_text.size() || depth > MaxDepth)
                {
                    return nullptr;
                }
                auto json = std::make_shared<Json>();
                const char c = m_text[m_at];
                if (c == '{')
                {
                    ++m_at;
                    JsonObject object;
                    Space();
                    if (Take('}'))
                    {
                        json->value = std::move(object);
                        return json;
                    }
                    do
                    {
                        std::string key;
                        if (!String(key) || !Take(':'))
                        {
                            return nullptr;
                        }
                        auto item = Value(depth + 1);
                        if (!item)
                        {
                            return nullptr;
                        }
                        object[key] = std::move(item);
                    } while (Take(','));
                    if (!Take('}'))
                    {
                        return nullptr;
                    }
                    json->value = std::move(object);
                    return json;
                }
                if (c == '[')
                {
                    ++m_at;
                    std::vector<std::shared_ptr<Json>> items;
                    if (Take(']'))
                    {
                        json->value = std::move(items);
                        return json;
                    }
                    do
                    {
                        auto item = Value(depth + 1);
                        if (!item)
                        {
                            return nullptr;
                        }
                        items.push_back(std::move(item));
                    } while (Take(','));
                    if (!Take(']'))
                    {
                        return nullptr;
                    }
                    json->value = std::move(items);
                    return json;
                }
                if (c == '"')
                {
                    std::string text;
                    if (!String(text))
                    {
                        return nullptr;
                    }
                    json->value = std::move(text);
                    return json;
                }
                for (const auto& [word, value] : {std::pair{"true", 1}, {"false", 0}, {"null", -1}})
                {
                    const std::string_view w = word;
                    if (m_text.compare(m_at, w.size(), w) == 0)
                    {
                        m_at += w.size();
                        if (value >= 0)
                        {
                            json->value = value == 1;
                        }
                        return json;
                    }
                }
                const char* start = m_text.c_str() + m_at;
                char* end = nullptr;
                const double number = g_ascii_strtod(start, &end);
                if (end == start)
                {
                    return nullptr;
                }
                m_at += static_cast<size_t>(end - start);
                json->value = number;
                return json;
            }

        private:
            static constexpr int MaxDepth = 32;

            void Space()
            {
                while (m_at < m_text.size() && g_ascii_isspace(m_text[m_at]))
                {
                    ++m_at;
                }
            }

            bool Take(char c)
            {
                Space();
                if (m_at < m_text.size() && m_text[m_at] == c)
                {
                    ++m_at;
                    return true;
                }
                return false;
            }

            // Escapes are kept as they are past the backslash: names here are plain, and a
            // capability's text has no control characters (GenCapabilitiesJson).
            bool String(std::string& out)
            {
                if (!Take('"'))
                {
                    return false;
                }
                while (m_at < m_text.size())
                {
                    const char c = m_text[m_at++];
                    if (c == '"')
                    {
                        return true;
                    }
                    if (c == '\\' && m_at < m_text.size())
                    {
                        out += m_text[m_at++];
                        continue;
                    }
                    out += c;
                }
                return false;
            }

            const std::string& m_text;
            size_t m_at{};
        };

        const Json* Member(const Json* json, const std::string& key)
        {
            const JsonObject* object = json ? std::get_if<JsonObject>(&json->value) : nullptr;
            if (object == nullptr)
            {
                return nullptr;
            }
            const auto found = object->find(key);
            return found == object->end() ? nullptr : found->second.get();
        }

        std::optional<int> Whole(const Json* json)
        {
            const double* number = json ? std::get_if<double>(&json->value) : nullptr;
            return number ? std::optional<int>(static_cast<int>(*number)) : std::nullopt;
        }

        // How much room a computer has for a job needing `needs`, best first; nullopt when it never takes it.
        std::optional<std::tuple<int, int, int>> Fit(const GenRoom& room, const std::vector<std::string>& needs, bool& now)
        {
            now = room.jobsFree > room.queued;
            for (const std::string& need : needs)
            {
                const auto found = room.resources.find(need);
                if (found == room.resources.end() || !found->second.limit)
                {
                    // Bounded only by gen-jobs.
                    continue;
                }
                if (*found->second.limit <= 0)
                {
                    return std::nullopt;
                }
                now = now && found->second.free.value_or(0) > 0;
            }
            return std::tuple{room.jobsFree - room.queued, -room.running, -room.queued};
        }
    }

    std::optional<GenRoom> ParseGenRoom(const std::string& statusJson)
    {
        JsonReader reader(statusJson);
        const std::shared_ptr<Json> root = reader.Value();
        const Json* slots = Member(root.get(), "slots");
        const Json* jobs = Member(slots, "jobs");
        if (jobs == nullptr)
        {
            return std::nullopt;
        }
        GenRoom room;
        room.jobsFree = Whole(Member(jobs, "free")).value_or(0);
        room.running = Whole(Member(jobs, "running")).value_or(0);
        room.queued = Whole(Member(slots, "queued")).value_or(0);
        if (const Json* fallback = Member(slots, "default"))
        {
            if (const std::string* name = std::get_if<std::string>(&fallback->value))
            {
                room.defaultResource = *name;
            }
        }
        if (const Json* resources = Member(slots, "resources"))
        {
            if (const JsonObject* object = std::get_if<JsonObject>(&resources->value))
            {
                for (const auto& [name, resource] : *object)
                {
                    room.resources[name] = {Whole(Member(resource.get(), "limit")), Whole(Member(resource.get(), "free"))};
                }
            }
        }
        if (const Json* offered = Member(slots, "capabilities"))
        {
            if (const JsonObject* object = std::get_if<JsonObject>(&offered->value))
            {
                GenCapabilities capabilities;
                for (const auto& [name, text] : *object)
                {
                    const std::string* value = text ? std::get_if<std::string>(&text->value) : nullptr;
                    if (ValidGenResource(name) && capabilities.size() < MaxGenCapabilities)
                    {
                        capabilities[name] = value ? SanitizeText(*value, MaxGenCapabilityTextBytes) : std::string();
                    }
                }
                room.capabilities = std::move(capabilities);
            }
        }
        if (const Json* services = Member(slots, "services"))
        {
            if (const auto* list = std::get_if<std::vector<std::shared_ptr<Json>>>(&services->value))
            {
                for (const std::shared_ptr<Json>& item : *list)
                {
                    const Json* name = Member(item.get(), "name");
                    const std::string* text = name ? std::get_if<std::string>(&name->value) : nullptr;
                    if (text == nullptr || !ValidGenResource(*text) || room.services.size() >= MaxGenServices)
                    {
                        continue;
                    }
                    GenRoom::Service service;
                    service.name = *text;
                    service.port = Whole(Member(item.get(), "port")).value_or(0);
                    const Json* state = Member(item.get(), "state");
                    const std::string* said = state ? std::get_if<std::string>(&state->value) : nullptr;
                    service.state = said && (*said == "up" || *said == "starting" || *said == "down") ? *said : "?";
                    const Json* needs = Member(item.get(), "needs");
                    if (const auto* names = needs ? std::get_if<std::vector<std::shared_ptr<Json>>>(&needs->value) : nullptr)
                    {
                        for (const std::shared_ptr<Json>& need : *names)
                        {
                            const std::string* resource = need ? std::get_if<std::string>(&need->value) : nullptr;
                            if (resource && ValidGenResource(*resource) && service.needs.size() < MaxGenNeeds)
                            {
                                service.needs.push_back(*resource);
                            }
                        }
                    }
                    room.services.push_back(std::move(service));
                }
            }
        }
        return room;
    }

    bool OffersAll(const GenRoom& room, const std::vector<std::string>& required)
    {
        if (required.empty())
        {
            return true;
        }
        if (!room.capabilities)
        {
            return false;
        }
        return std::all_of(required.begin(), required.end(), [&](const std::string& name) { return room.capabilities->count(name) > 0; });
    }

    std::string OffersRefusal(const std::string& name, const GenRoom& room, const std::vector<std::string>& required)
    {
        if (OffersAll(room, required))
        {
            return {};
        }
        if (!room.capabilities)
        {
            return name + "'s Gibson is older and says nothing of capabilities, so it cannot take a job that requires " + JoinGenNeeds(required) +
                   " (update it first).";
        }
        return GenRequiresRefusal(*room.capabilities, required, name);
    }

    std::string NoOffererText(const std::vector<GenCandidate>& candidates, const std::vector<std::string>& required)
    {
        std::string text = "None of the computers online offers ";
        for (size_t i = 0; i < required.size(); ++i)
        {
            text += (i == 0 ? "" : i + 1 == required.size() ? " and " : ", ") + required[i];
        }
        text += ".";
        for (const GenCandidate& candidate : candidates)
        {
            const GenRoom& room = candidate.room;
            text += " " + candidate.peer.name + (room.capabilities ? " offers " + GenCapabilityNames(*room.capabilities) : " says nothing of capabilities (an older Gibson)") + ".";
        }
        return text;
    }

    int PickPeer(const std::vector<GenCandidate>& candidates, const std::vector<std::string>& needs, const std::vector<std::string>& required)
    {
        int best = -1;
        bool bestNow = false;
        std::tuple<int, int, int> bestRoom;
        for (size_t i = 0; i < candidates.size(); ++i)
        {
            const GenRoom& room = candidates[i].room;
            if (!OffersAll(room, required))
            {
                continue;
            }
            const std::vector<std::string> wanted = needs.empty() ? std::vector<std::string>{room.defaultResource} : needs;
            bool now = false;
            const auto fit = Fit(room, wanted, now);
            if (!fit)
            {
                continue;
            }
            // One where it starts now beats any where it waits; then the most room.
            const auto waitRank = std::tuple{-room.queued, -room.running};
            const auto rank = now ? *fit : std::tuple{std::get<0>(waitRank), std::get<1>(waitRank), 0};
            if (best < 0 || (now && !bestNow) || (now == bestNow && rank > bestRoom))
            {
                best = static_cast<int>(i);
                bestNow = now;
                bestRoom = rank;
            }
        }
        return best;
    }

    std::string GenRoomText(const GenRoom& room)
    {
        std::string text = std::to_string(std::max(0, room.jobsFree)) + (room.jobsFree == 1 ? " job" : " jobs") + " free";
        for (const auto& [name, resource] : room.resources)
        {
            if (resource.limit)
            {
                text += " · " + name + " " + std::to_string(resource.free.value_or(0)) + " of " + std::to_string(*resource.limit) + " free";
            }
        }
        if (room.queued > 0)
        {
            text += " · " + std::to_string(room.queued) + " waiting";
        }
        return text;
    }

    std::string OffersText(const std::vector<GenOffer>& offers)
    {
        std::string text;
        for (const GenOffer& offer : offers)
        {
            const std::string where = offer.peer.address.empty() ? "-" : offer.peer.address;
            text += (text.empty() ? "" : "\n") + offer.peer.name + "  " + where + "  ";
            if (!offer.room)
            {
                text += offer.why.empty() ? "takes no jobs\n" : offer.why + "\n";
                continue;
            }
            text += GenRoomText(*offer.room) + "\n";
            for (const GenRoom::Service& service : offer.room->services)
            {
                text += "  service " + service.name + " on port " + std::to_string(service.port) + ": " + service.state +
                        (service.needs.empty() ? std::string() : " · " + JoinGenNeeds(service.needs)) + "\n";
            }
            if (!offer.room->capabilities)
            {
                text += "  (an older Gibson: says nothing of what it offers)\n";
                continue;
            }
            if (offer.room->capabilities->empty())
            {
                text += "  (offers nothing: [gen-capabilities] in its gibson.conf)\n";
                continue;
            }
            size_t width = 0;
            for (const auto& [name, what] : *offer.room->capabilities)
            {
                width = std::max(width, name.size());
            }
            for (const auto& [name, what] : *offer.room->capabilities)
            {
                std::string padded = name;
                padded.resize(width, ' ');
                text += "  " + padded + "  " + what + "\n";
            }
        }
        return text;
    }

    std::string OffersJson(const std::vector<GenOffer>& offers)
    {
        std::string json = "[";
        for (size_t i = 0; i < offers.size(); ++i)
        {
            const GenOffer& offer = offers[i];
            const ApiPeer& peer = offer.peer;
            json += std::string(i == 0 ? "\n  " : ",\n  ") + "{\"name\":" + JsonString(SanitizeText(peer.name, MaxPeerNameBytes)) +
                    ",\"fingerprint\":" + JsonString(peer.fingerprint) + ",\"address\":" + JsonString(peer.address) + ",\"port\":" +
                    std::to_string(peer.port) + ",\"user\":" + JsonString(peer.user) + ",\"capabilities\":";
            if (offer.room && offer.room->capabilities)
            {
                json += GenCapabilitiesJson(*offer.room->capabilities);
            }
            else
            {
                json += "null";
            }
            json += ",\"slots\":";
            if (!offer.room)
            {
                json += "null,\"error\":" + JsonString(offer.why.empty() ? std::string("takes no jobs") : offer.why) + "}";
                continue;
            }
            const GenRoom& room = *offer.room;
            const auto number = [](const std::optional<int>& value) { return value ? std::to_string(*value) : std::string("null"); };
            json += "{\"jobs\":{\"free\":" + std::to_string(std::max(0, room.jobsFree)) + ",\"running\":" + std::to_string(room.running) +
                    "},\"queued\":" + std::to_string(room.queued) + ",\"resources\":{";
            bool first = true;
            for (const auto& [name, resource] : room.resources)
            {
                json += (first ? "" : ",") + JsonString(name) + ":{\"limit\":" + number(resource.limit) + ",\"free\":" + number(resource.free) + "}";
                first = false;
            }
            json += "},\"services\":[";
            for (size_t s = 0; s < room.services.size(); ++s)
            {
                const GenRoom::Service& service = room.services[s];
                json += std::string(s ? "," : "") + "{\"name\":" + JsonString(service.name) + ",\"port\":" + std::to_string(service.port) +
                        ",\"state\":" + JsonString(service.state) + ",\"needs\":[";
                for (size_t n = 0; n < service.needs.size(); ++n)
                {
                    json += (n ? "," : "") + JsonString(service.needs[n]);
                }
                json += "]}";
            }
            json += "]}}";
        }
        return json + (offers.empty() ? "]\n" : "\n]\n");
    }

    std::vector<std::string> SpecNeeds(const std::string& specJson)
    {
        JsonReader reader(specJson);
        const std::shared_ptr<Json> root = reader.Value();
        const Json* needs = Member(root.get(), "needs");
        std::vector<std::string> names;
        if (needs == nullptr)
        {
            return names;
        }
        if (const std::string* one = std::get_if<std::string>(&needs->value))
        {
            names.push_back(*one);
        }
        else if (const auto* many = std::get_if<std::vector<std::shared_ptr<Json>>>(&needs->value))
        {
            for (const auto& item : *many)
            {
                if (const std::string* name = item ? std::get_if<std::string>(&item->value) : nullptr)
                {
                    names.push_back(*name);
                }
            }
        }
        std::sort(names.begin(), names.end());
        names.erase(std::unique(names.begin(), names.end()), names.end());
        return names;
    }
}
