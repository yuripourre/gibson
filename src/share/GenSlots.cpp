#include "GenSlots.h"

#include "Generation.h"
#include "LocalApi.h"
#include "Names.h"

#include <glib.h>

#include <algorithm>
#include <charconv>
#include <set>

namespace Gibson
{
    namespace
    {
        constexpr size_t MaxJsonDepth = 64;

        // Just enough JSON to find one top-level key of an object and read a
        // string or an array of strings there; everything else is skipped.
        class SpecScanner
        {
        public:
            explicit SpecScanner(std::string_view text)
                : m_text{text}
            {
            }

            // The value of `key` at the top level: a string, or each string of an
            // array (`list`). False when the text is not an object (`found` false),
            // or the value is something else (`found` true).
            bool Find(std::string_view key, bool& found, std::vector<std::string>& values, bool& list)
            {
                found = false;
                Space();
                if (!Take('{'))
                {
                    return false;
                }
                Space();
                if (Take('}'))
                {
                    return true;
                }
                while (true)
                {
                    Space();
                    std::string name;
                    if (!String(name))
                    {
                        return false;
                    }
                    Space();
                    if (!Take(':'))
                    {
                        return false;
                    }
                    Space();
                    if (name == key)
                    {
                        found = true;
                        return Strings(values, list);
                    }
                    if (!Skip(0))
                    {
                        return false;
                    }
                    Space();
                    if (Take('}'))
                    {
                        return true;
                    }
                    if (!Take(','))
                    {
                        return false;
                    }
                }
            }

        private:
            bool Strings(std::vector<std::string>& values, bool& list)
            {
                list = Peek() == '[';
                if (!list)
                {
                    std::string one;
                    if (!String(one))
                    {
                        return false;
                    }
                    values.push_back(std::move(one));
                    return true;
                }
                Take('[');
                Space();
                if (Take(']'))
                {
                    return true;
                }
                while (true)
                {
                    Space();
                    std::string one;
                    if (!String(one))
                    {
                        return false;
                    }
                    values.push_back(std::move(one));
                    Space();
                    if (Take(']'))
                    {
                        return true;
                    }
                    if (!Take(','))
                    {
                        return false;
                    }
                }
            }

            bool Skip(size_t depth)
            {
                if (depth > MaxJsonDepth)
                {
                    return false;
                }
                Space();
                const char c = Peek();
                if (c == '"')
                {
                    std::string ignored;
                    return String(ignored);
                }
                if (c == '{' || c == '[')
                {
                    const char close = c == '{' ? '}' : ']';
                    ++m_at;
                    Space();
                    if (Take(close))
                    {
                        return true;
                    }
                    while (true)
                    {
                        Space();
                        if (c == '{')
                        {
                            std::string ignored;
                            if (!String(ignored))
                            {
                                return false;
                            }
                            Space();
                            if (!Take(':'))
                            {
                                return false;
                            }
                        }
                        if (!Skip(depth + 1))
                        {
                            return false;
                        }
                        Space();
                        if (Take(close))
                        {
                            return true;
                        }
                        if (!Take(','))
                        {
                            return false;
                        }
                    }
                }
                // A number, true, false or null: up to the next delimiter.
                const size_t start = m_at;
                while (m_at < m_text.size() && std::string_view(",}] \t\r\n").find(m_text[m_at]) == std::string_view::npos)
                {
                    ++m_at;
                }
                return m_at > start;
            }

            // A JSON string; escapes other than \uXXXX are kept as the character they stand for.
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
                    if (c == '\\')
                    {
                        if (m_at >= m_text.size())
                        {
                            return false;
                        }
                        const char escaped = m_text[m_at++];
                        if (escaped == 'u')
                        {
                            if (m_at + 4 > m_text.size())
                            {
                                return false;
                            }
                            // Not a name any resource can have: kept as a mark that fails the name check.
                            m_at += 4;
                            out += '?';
                            continue;
                        }
                        out += escaped;
                        continue;
                    }
                    out += c;
                }
                return false;
            }

            void Space()
            {
                while (m_at < m_text.size() && g_ascii_isspace(m_text[m_at]))
                {
                    ++m_at;
                }
            }

            char Peek() const { return m_at < m_text.size() ? m_text[m_at] : '\0'; }

            bool Take(char c)
            {
                if (Peek() != c)
                {
                    return false;
                }
                ++m_at;
                return true;
            }

            std::string_view m_text;
            size_t m_at{};
        };

        // How many running jobs hold `resource`, and which slots.
        std::set<int> HeldSlots(const std::vector<GenSlotMap>& running, const std::string& resource)
        {
            std::set<int> held;
            for (const GenSlotMap& job : running)
            {
                const auto found = job.find(resource);
                if (found != job.end())
                {
                    held.insert(found->second);
                }
            }
            return held;
        }

        int Used(const std::vector<GenSlotMap>& running, const std::string& resource)
        {
            return static_cast<int>(std::count_if(running.begin(), running.end(), [&](const GenSlotMap& job) { return job.count(resource) > 0; }));
        }

        std::string Number(int value)
        {
            return std::to_string(value);
        }
    }

    bool ValidGenResource(std::string_view name)
    {
        if (name.empty() || name.size() > MaxGenResourceNameBytes || !(g_ascii_islower(name.front()) || g_ascii_isdigit(name.front())))
        {
            return false;
        }
        return std::all_of(name.begin(), name.end(), [](char c) { return g_ascii_islower(c) || g_ascii_isdigit(c) || c == '.' || c == '_' || c == '-'; });
    }

    std::optional<std::vector<std::string>> ParseGenNeeds(std::string_view text)
    {
        std::set<std::string> names;
        size_t at = 0;
        while (at < text.size())
        {
            const size_t end = std::min(text.find_first_of(", \t", at), text.size());
            std::string name(text.substr(at, end - at));
            at = end + 1;
            if (name.empty())
            {
                continue;
            }
            for (char& c : name)
            {
                c = g_ascii_tolower(c);
            }
            if (!ValidGenResource(name))
            {
                return std::nullopt;
            }
            names.insert(std::move(name));
            if (names.size() > MaxGenNeeds)
            {
                return std::nullopt;
            }
        }
        return std::vector<std::string>(names.begin(), names.end());
    }

    std::string JoinGenNeeds(const std::vector<std::string>& needs)
    {
        std::string text;
        for (const std::string& need : needs)
        {
            text += (text.empty() ? "" : ",") + need;
        }
        return text;
    }

    std::vector<std::string> MergeGenNeeds(const std::vector<std::string>& a, const std::vector<std::string>& b)
    {
        std::set<std::string> all(a.begin(), a.end());
        all.insert(b.begin(), b.end());
        return {all.begin(), all.end()};
    }

    std::vector<std::string> GenNeedsOrDefault(const std::vector<std::string>& needs)
    {
        return needs.empty() ? std::vector<std::string>{DefaultGenResource} : needs;
    }

    namespace
    {
        // spec.json's top-level `key`: names, as "needs" and "requires" take them.
        std::optional<std::vector<std::string>> SpecNames(std::string_view spec, std::string_view key, std::string_view what, size_t most,
            std::string& error)
        {
            error.clear();
            SpecScanner scanner(spec);
            bool found = false;
            bool list = false;
            std::vector<std::string> values;
            const bool read = scanner.Find(key, found, values, list);
            if (!found)
            {
                return std::vector<std::string>{};
            }
            const auto bad = [&] {
                error = "The spec's \"" + std::string(key) + "\" must be a " + std::string(what) + " name or a list of them (" + std::to_string(most) +
                        " at most, each 1-32 of a-z, 0-9, dot, dash, underscore).";
                return std::nullopt;
            };
            if (!read)
            {
                return bad();
            }
            std::vector<std::string> names;
            for (const std::string& value : values)
            {
                const std::optional<std::vector<std::string>> parsed = ParseGenNeeds(value);
                // In a list, each string is one name.
                if (!parsed || (list && parsed->size() != 1))
                {
                    return bad();
                }
                names = MergeGenNeeds(names, *parsed);
            }
            if (names.size() > most)
            {
                return bad();
            }
            return names;
        }
    }

    std::optional<std::vector<std::string>> GenSpecNeeds(std::string_view spec, std::string& error)
    {
        return SpecNames(spec, "needs", "resource", MaxGenNeeds, error);
    }

    std::optional<std::vector<std::string>> GenSpecRequires(std::string_view spec, std::string& error)
    {
        return SpecNames(spec, "requires", "capability", MaxGenRequires, error);
    }

    std::string GenSpecWorker(std::string_view spec)
    {
        SpecScanner scanner(spec);
        bool found = false;
        bool list = false;
        std::vector<std::string> values;
        if (!scanner.Find("worker", found, values, list) || !found || list || values.size() != 1 || !ValidGenWorkerName(values[0]))
        {
            return {};
        }
        return values[0];
    }

    std::optional<int> GenLimits::LimitOf(const std::string& resource) const
    {
        const auto found = resources.find(resource);
        if (found == resources.end())
        {
            return std::nullopt;
        }
        return found->second;
    }

    std::string GenNeedsRefusal(const GenLimits& limits, const std::vector<std::string>& needs)
    {
        for (const std::string& need : needs)
        {
            if (limits.LimitOf(need) == 0)
            {
                return "That computer runs no jobs that need " + need + " (" + need + " = 0 in its gibson.conf).";
            }
        }
        return {};
    }

    std::string GenCapabilityNames(const GenCapabilities& offered)
    {
        std::string names;
        for (const auto& [name, text] : offered)
        {
            names += (names.empty() ? "" : ", ") + name;
        }
        return names.empty() ? "nothing" : names;
    }

    std::string GenRequiresRefusal(const GenCapabilities& offered, const std::vector<std::string>& required, const std::string& who)
    {
        std::string missing;
        for (const std::string& name : required)
        {
            if (offered.count(name) == 0)
            {
                missing += (missing.empty() ? "" : ", ") + name;
            }
        }
        if (missing.empty())
        {
            return {};
        }
        return who + " does not offer " + missing + "; it offers: " + GenCapabilityNames(offered) + ".";
    }

    std::string GenCapabilitiesJson(const GenCapabilities& offered)
    {
        std::string out = "{";
        for (const auto& [name, text] : offered)
        {
            out += (out.size() == 1 ? "" : ",") + JsonString(name) + ":" + JsonString(text.empty() ? std::string() : SanitizeText(text, MaxGenCapabilityTextBytes));
        }
        return out + "}";
    }

    std::string EncodeGenSlots(const GenSlotMap& slots)
    {
        std::string text;
        for (const auto& [resource, slot] : slots)
        {
            text += (text.empty() ? "" : ",") + resource + ":" + std::to_string(slot);
        }
        return text;
    }

    std::optional<GenSlotMap> ParseGenSlots(std::string_view text)
    {
        GenSlotMap slots;
        size_t at = 0;
        while (at < text.size())
        {
            const size_t end = std::min(text.find(',', at), text.size());
            const std::string_view item = text.substr(at, end - at);
            at = end + 1;
            const size_t colon = item.find(':');
            if (colon == std::string_view::npos)
            {
                return std::nullopt;
            }
            const std::string name(item.substr(0, colon));
            const std::string_view number = item.substr(colon + 1);
            int slot = -1;
            const auto [stop, ec] = std::from_chars(number.data(), number.data() + number.size(), slot);
            if (!ValidGenResource(name) || ec != std::errc{} || stop != number.data() + number.size() || slot < 0 || slot >= MaxGenJobsAtOnce)
            {
                return std::nullopt;
            }
            slots[name] = slot;
        }
        return slots;
    }

    std::vector<size_t> PickGenStarts(const GenLimits& limits, const std::vector<GenSlotMap>& running,
        const std::vector<std::vector<std::string>>& line, const std::vector<GenSlotMap>& services)
    {
        int jobs = static_cast<int>(running.size());
        std::map<std::string, int> used;
        std::map<std::string, int> claimed;
        for (const std::vector<GenSlotMap>* holders : {&running, &services})
        {
            for (const GenSlotMap& holder : *holders)
            {
                for (const auto& [resource, slot] : holder)
                {
                    ++used[resource];
                }
            }
        }
        const int total = std::clamp(limits.jobs, 1, MaxGenJobsAtOnce);
        std::vector<size_t> picks;
        for (size_t i = 0; i < line.size(); ++i)
        {
            const std::vector<std::string> needs = GenNeedsOrDefault(line[i]);
            // One that can never run claims nothing (GenJobs ends it).
            if (!GenNeedsRefusal(limits, needs).empty())
            {
                continue;
            }
            bool fits = jobs < total;
            for (const std::string& need : needs)
            {
                const std::optional<int> limit = limits.LimitOf(need);
                if (limit && used[need] + claimed[need] + 1 > *limit)
                {
                    fits = false;
                }
            }
            if (fits)
            {
                picks.push_back(i);
                ++jobs;
                for (const std::string& need : needs)
                {
                    ++used[need];
                }
            }
            else
            {
                for (const std::string& need : needs)
                {
                    ++claimed[need];
                }
            }
        }
        return picks;
    }

    bool GenFitsBehind(const GenLimits& limits, const std::vector<GenSlotMap>& running, const std::vector<std::vector<std::string>>& line,
        const std::vector<std::string>& needs, const std::vector<GenSlotMap>& services)
    {
        std::vector<std::vector<std::string>> behind = line;
        behind.push_back(needs);
        const std::vector<size_t> picks = PickGenStarts(limits, running, behind, services);
        return !picks.empty() && picks.back() == line.size();
    }

    GenSlotMap TakeGenSlots(const std::vector<GenSlotMap>& running, const std::vector<std::string>& needs)
    {
        GenSlotMap slots;
        for (const std::string& need : GenNeedsOrDefault(needs))
        {
            const std::set<int> held = HeldSlots(running, need);
            int slot = 0;
            while (held.count(slot) > 0)
            {
                ++slot;
            }
            slots[need] = slot;
        }
        return slots;
    }

    std::vector<std::pair<std::string, std::string>> GenSlotsEnvironment(const GenLimits& limits, const GenSlotMap& slots)
    {
        std::string needs;
        std::string held;
        for (const auto& [resource, slot] : slots)
        {
            needs += (needs.empty() ? "" : ",") + resource;
            held += (held.empty() ? "" : ",") + resource + ":" + std::to_string(slot);
            if (const std::optional<int> limit = limits.LimitOf(resource))
            {
                held += "/" + std::to_string(*limit);
            }
        }
        return {{"GIBSON_NEEDS", needs}, {"GIBSON_SLOTS", held}};
    }

    std::string GenSlotsJson(const GenLimits& limits, const std::vector<GenSlotMap>& running, const std::vector<std::vector<std::string>>& line,
        const std::vector<GenSlotMap>& services)
    {
        std::vector<GenSlotMap> holders = running;
        holders.insert(holders.end(), services.begin(), services.end());
        const int total = std::clamp(limits.jobs, 1, MaxGenJobsAtOnce);
        const int jobs = static_cast<int>(running.size());
        std::map<std::string, int> claimed;
        for (const std::vector<std::string>& waiting : line)
        {
            for (const std::string& need : GenNeedsOrDefault(waiting))
            {
                ++claimed[need];
            }
        }
        // The resources with a limit, and any other one a job holds now.
        std::set<std::string> names;
        for (const auto& [resource, limit] : limits.resources)
        {
            names.insert(resource);
        }
        for (const GenSlotMap& holder : holders)
        {
            for (const auto& [resource, slot] : holder)
            {
                names.insert(resource);
            }
        }
        std::string out = "{\"jobs\":{\"limit\":" + Number(total) + ",\"running\":" + Number(jobs) + ",\"free\":" + Number(std::max(0, total - jobs)) + "}";
        out += ",\"resources\":{";
        bool first = true;
        for (const std::string& name : names)
        {
            const std::optional<int> limit = limits.LimitOf(name);
            const int used = Used(holders, name);
            out += (first ? "" : ",") + JsonString(name) + ":{\"limit\":" + (limit ? Number(*limit) : std::string("null")) + ",\"used\":" + Number(used) +
                   ",\"free\":" + (limit ? Number(std::max(0, *limit - used - claimed[name])) : std::string("null")) + "}";
            first = false;
        }
        out += "},\"default\":" + JsonString(DefaultGenResource) + ",\"queued\":" + Number(static_cast<int>(line.size()));
        out += ",\"capabilities\":" + GenCapabilitiesJson(limits.capabilities) + "}";
        return out;
    }

    std::string GenSlotsText(const GenLimits& limits, const std::vector<GenSlotMap>& running, const std::vector<GenSlotMap>& services)
    {
        std::vector<GenSlotMap> holders = running;
        holders.insert(holders.end(), services.begin(), services.end());
        const int total = std::clamp(limits.jobs, 1, MaxGenJobsAtOnce);
        std::string text = std::to_string(running.size()) + " of " + std::to_string(total) + (total == 1 ? " job" : " jobs");
        for (const auto& [resource, limit] : limits.resources)
        {
            text += " · " + resource + " " + std::to_string(Used(holders, resource)) + " of " + std::to_string(limit);
        }
        return text;
    }
}
