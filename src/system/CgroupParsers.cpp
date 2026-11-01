#include "CgroupParsers.h"

#include <algorithm>
#include <cstdlib>

namespace Gibson
{
    std::optional<std::pair<std::string, std::string>> ContainerScope(std::string_view name)
    {
        if (!name.ends_with(".scope"))
        {
            return std::nullopt;
        }
        name.remove_suffix(6);
        if (name.starts_with("docker-"))
        {
            return std::pair{std::string("docker"), std::string(name.substr(7))};
        }
        if (name.starts_with("libpod-") && !name.starts_with("libpod-conmon-"))
        {
            return std::pair{std::string("podman"), std::string(name.substr(7))};
        }
        return std::nullopt;
    }

    namespace
    {
        // The string value after `key` (as `"key":"`) within [from, to), or empty.
        std::string StringAfter(std::string_view json, std::string_view key, size_t from, size_t to)
        {
            const size_t at = json.substr(0, to).find(key, from);
            if (at == std::string_view::npos)
            {
                return {};
            }
            const size_t start = at + key.size();
            size_t end = json.find('"', start);
            if (end == std::string_view::npos || end > to)
            {
                return {};
            }
            // An escaped string inside a string ends in \".
            if (end > start && json[end - 1] == '\\')
            {
                --end;
            }
            return std::string(json.substr(start, end - start));
        }

        // Each object of a list, found by its id key, with the given fields.
        std::vector<ContainerName> Names(std::string_view json, std::string_view idKey, std::string_view namesKey, std::string_view imageKey)
        {
            std::vector<ContainerName> names;
            size_t at = json.find(idKey);
            while (at != std::string_view::npos)
            {
                const size_t next = json.find(idKey, at + idKey.size());
                const size_t end = next == std::string_view::npos ? json.size() : next;
                ContainerName container;
                container.id = StringAfter(json, idKey, at, end);
                container.name = StringAfter(json, namesKey, at, end);
                if (container.name.starts_with('/'))
                {
                    container.name.erase(0, 1);
                }
                container.image = StringAfter(json, imageKey, at, end);
                if (!container.id.empty())
                {
                    names.push_back(std::move(container));
                }
                at = next;
            }
            return names;
        }
    }

    std::vector<ContainerName> DockerNames(std::string_view json)
    {
        return Names(json, "\"Id\":\"", "\"Names\":[\"", "\"Image\":\"");
    }

    std::vector<ContainerName> PodmanNames(std::string_view json)
    {
        // The image's name sits in a JSON string inside the JSON, escaped.
        return Names(json, "\"id\":\"", "\"names\":[\"", "\\\"image-name\\\":\\\"");
    }

    namespace
    {
        // What a unit runs, as the launcher named it: its id unescaped,
        // without the launcher's prefix, the pid or the instance; and
        // whether a launcher started it as an app (an "app-" unit).
        struct UnitApp
        {
            std::string id;
            bool launched{};
        };

        UnitApp ReadUnit(std::string_view unit)
        {
            std::string name(unit);
            const bool scope = name.ends_with(".scope");
            for (std::string_view suffix : {".scope", ".service", ".slice"})
            {
                if (name.ends_with(suffix))
                {
                    name.resize(name.size() - suffix.size());
                    break;
                }
            }
            if (const size_t at = name.find('@'); at != std::string::npos)
            {
                name.resize(at);
            }
            // A scope ends in the pid that started it.
            if (const size_t dash = name.rfind('-'); scope && dash != std::string::npos && dash + 1 < name.size() &&
                std::all_of(name.begin() + static_cast<long>(dash) + 1, name.end(), [](char c) { return c >= '0' && c <= '9'; }))
            {
                name.resize(dash);
            }
            // Escaped dashes (\x2d) are part of the name, plain ones separate
            // the launcher's prefixes from it.
            const bool launched = name.starts_with("app-");
            if (launched)
            {
                name.erase(0, 4);
                for (std::string_view launcher : {"gnome-", "flatpak-"})
                {
                    if (name.starts_with(launcher))
                    {
                        name.erase(0, launcher.size());
                        break;
                    }
                }
            }
            else if (name.starts_with("dbus-"))
            {
                // "dbus-:1.2-org.example.Service"
                const size_t dash = name.find('-', 5);
                name.erase(0, dash == std::string::npos ? 5 : dash + 1);
            }

            std::string plain;
            for (size_t i = 0; i < name.size(); ++i)
            {
                if (name[i] == '\\' && i + 3 < name.size() && name[i + 1] == 'x')
                {
                    plain += static_cast<char>(std::strtol(name.substr(i + 2, 2).c_str(), nullptr, 16));
                    i += 3;
                }
                else
                {
                    plain += name[i];
                }
            }
            return {plain, launched};
        }
    }

    std::string AppName(std::string_view unit)
    {
        std::string name = ReadUnit(unit).id;
        // Reverse-DNS ids drop their domain: "org.mozilla.firefox" → "firefox".
        const size_t first = name.find('.');
        const size_t second = first == std::string::npos ? first : name.find('.', first + 1);
        if (second != std::string::npos && second + 1 < name.size() && first >= 2 && first <= 3 &&
            std::all_of(name.begin(), name.begin() + static_cast<long>(first), [](char c) { return c >= 'a' && c <= 'z'; }))
        {
            name.erase(0, second + 1);
        }
        return name;
    }

    std::string AppDesktopId(std::string_view unit)
    {
        UnitApp app = ReadUnit(unit);
        return app.launched ? std::move(app.id) : std::string{};
    }

    std::string ParentAppUnit(std::string_view cgroupPath)
    {
        for (const char* slice : {"/app.slice/", "/session.slice/"})
        {
            const size_t at = cgroupPath.find(slice);
            if (at == std::string_view::npos)
            {
                continue;
            }
            const size_t start = at + std::char_traits<char>::length(slice);
            const size_t end = cgroupPath.find('/', start);
            return std::string(cgroupPath.substr(start, end == std::string_view::npos ? end : end - start));
        }
        return {};
    }
}
