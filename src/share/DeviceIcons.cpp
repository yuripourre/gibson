#include "DeviceIcons.h"

#include "DataPaths.h"
#include "DeviceRisk.h"

#include "VecMath.h"

#include <glib.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace Gibson
{
    namespace
    {
        constexpr size_t MaxManifestBytes = 16 * 1024;
        constexpr float RadiansPerDegree = Pi / 180.0f;

        std::string Trimmed(const std::string& text)
        {
            const size_t first = text.find_first_not_of(" \t\r");
            if (first == std::string::npos)
            {
                return {};
            }
            return text.substr(first, text.find_last_not_of(" \t\r") - first + 1);
        }

        std::string Folded(const std::string& text)
        {
            g_autofree char* folded = g_utf8_casefold(text.c_str(), -1);
            return folded != nullptr ? std::string(folded) : std::string{};
        }

        std::vector<std::string> Words(const std::string& text)
        {
            std::vector<std::string> words;
            size_t start = 0;
            while (start <= text.size())
            {
                size_t end = text.find(',', start);
                end = end == std::string::npos ? text.size() : end;
                if (std::string word = Folded(Trimmed(text.substr(start, end - start))); !word.empty())
                {
                    words.push_back(std::move(word));
                }
                start = end + 1;
            }
            return words;
        }

        bool KnownKind(const std::string& kind)
        {
            return kind == "phone" || kind == "tv" || kind == "speaker" || kind == "router" || kind == "computer" || kind == "printer";
        }

        const char* KindToken(DeviceKind kind)
        {
            switch (kind)
            {
            case DeviceKind::Phone:
                return "phone";
            case DeviceKind::Tv:
                return "tv";
            case DeviceKind::Speaker:
                return "speaker";
            case DeviceKind::Router:
                return "router";
            case DeviceKind::Computer:
                return "computer";
            case DeviceKind::Printer:
                return "printer";
            case DeviceKind::Unknown:
                return "";
            }
            return "";
        }

        std::string ResolvedModel(const std::string& path)
        {
            if (path.empty() || path[0] == '/')
            {
                return path;
            }
            std::string expanded = path;
            if (expanded.rfind("~/", 0) == 0)
            {
                expanded = std::string(g_get_home_dir()) + expanded.substr(1);
                if (!expanded.empty() && expanded[0] == '/')
                {
                    return expanded;
                }
            }
            if (const std::string found = ShareDataFile(expanded.c_str()); !found.empty())
            {
                return found;
            }
            return path;
        }
    }

    std::optional<DeviceIconRule> ParseDeviceIcon(const std::string& text)
    {
        if (text.size() > MaxManifestBytes)
        {
            return std::nullopt;
        }
        DeviceIconRule rule;
        size_t start = 0;
        while (start < text.size())
        {
            size_t end = text.find('\n', start);
            end = end == std::string::npos ? text.size() : end;
            const std::string line = Trimmed(text.substr(start, end - start));
            start = end + 1;
            const size_t equals = line.find('=');
            if (line.empty() || line[0] == '#' || equals == std::string::npos)
            {
                continue;
            }
            const std::string key = Trimmed(line.substr(0, equals));
            const std::string value = Trimmed(line.substr(equals + 1));
            if (key == "id")
            {
                rule.id = value;
            }
            else if (key == "words")
            {
                rule.words = Words(value);
            }
            else if (key == "kind")
            {
                rule.kind = Folded(value);
            }
            else if (key == "model")
            {
                rule.model = value;
            }
            else if (key == "yaw")
            {
                char* end = nullptr;
                const float degrees = std::strtof(value.c_str(), &end);
                if (end != value.c_str() && std::isfinite(degrees))
                {
                    while (*end == ' ' || *end == '\t')
                    {
                        ++end;
                    }
                    if (*end == '\0')
                    {
                        rule.yaw = degrees * RadiansPerDegree;
                    }
                }
            }
        }
        if (rule.id.empty() || rule.model.empty() || (rule.words.empty() && !KnownKind(rule.kind)) || !g_utf8_validate(rule.id.c_str(), -1, nullptr))
        {
            return std::nullopt;
        }
        if (!rule.kind.empty() && !KnownKind(rule.kind))
        {
            rule.kind.clear();
        }
        return rule;
    }

    std::vector<DeviceIconRule> LoadDeviceIcons(const std::vector<std::string>& folders)
    {
        std::vector<DeviceIconRule> rules;
        for (const std::string& folder : folders)
        {
            g_autoptr(GDir) dir = g_dir_open(folder.c_str(), 0, nullptr);
            if (dir == nullptr)
            {
                continue;
            }
            std::vector<std::string> names;
            for (const char* name = g_dir_read_name(dir); name != nullptr; name = g_dir_read_name(dir))
            {
                const std::string file = name;
                if (file.size() > 4 && file.compare(file.size() - 4, 4, ".ini") == 0)
                {
                    names.push_back(file);
                }
            }
            std::sort(names.begin(), names.end());
            for (const std::string& name : names)
            {
                g_autofree char* path = g_build_filename(folder.c_str(), name.c_str(), nullptr);
                g_autofree char* text = nullptr;
                if (!g_file_get_contents(path, &text, nullptr, nullptr))
                {
                    continue;
                }
                std::optional<DeviceIconRule> rule = ParseDeviceIcon(text);
                if (!rule)
                {
                    continue;
                }
                rule->model = ResolvedModel(rule->model);
                const auto same = std::find_if(rules.begin(), rules.end(), [&](const DeviceIconRule& other) { return other.id == rule->id; });
                if (same != rules.end())
                {
                    *same = std::move(*rule);
                }
                else
                {
                    rules.push_back(std::move(*rule));
                }
            }
        }
        return rules;
    }

    const DeviceIconRule* IconForDevice(const std::vector<DeviceIconRule>& rules, const NetworkDevice& device)
    {
        const std::string haystack = Folded(device.name + "\n" + device.model + "\n" + device.label);
        const std::string kind = KindToken(KindOfDevice(device));
        const DeviceIconRule* fallback = nullptr;
        for (const DeviceIconRule& rule : rules)
        {
            const bool words = !rule.words.empty() &&
                               std::any_of(rule.words.begin(), rule.words.end(), [&](const std::string& word) { return haystack.find(word) != std::string::npos; });
            if (!rule.words.empty())
            {
                if (words && (rule.kind.empty() || rule.kind == kind))
                {
                    return &rule;
                }
            }
            else if (fallback == nullptr && !rule.kind.empty() && rule.kind == kind)
            {
                fallback = &rule;
            }
        }
        return fallback;
    }
}
