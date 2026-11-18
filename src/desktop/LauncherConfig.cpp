#include "LauncherConfig.h"

#include <algorithm>
#include <cctype>

namespace Gibson
{
    namespace
    {
        std::string_view Trim(std::string_view text)
        {
            while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front())))
            {
                text.remove_prefix(1);
            }
            while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())))
            {
                text.remove_suffix(1);
            }
            return text;
        }

        std::string FolderKey(std::string_view folder)
        {
            folder = Trim(folder);
            while (folder.size() > 1 && (folder.back() == '\\' || folder.back() == '/'))
            {
                folder.remove_suffix(1);
            }
            std::string key{folder};
            std::transform(key.begin(), key.end(), key.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return key;
        }
    }

    LauncherConfig ParseLauncherConfig(std::string_view text)
    {
        LauncherConfig config;
        while (!text.empty())
        {
            const size_t end = text.find('\n');
            std::string_view line = Trim(text.substr(0, end));
            text = end == std::string_view::npos ? std::string_view{} : text.substr(end + 1);
            if (line.empty() || line.front() == '#' || line.front() == ';')
            {
                continue;
            }
            const size_t equals = line.find('=');
            if (equals == std::string_view::npos)
            {
                continue;
            }
            const std::string_view key = Trim(line.substr(0, equals));
            const std::string_view value = Trim(line.substr(equals + 1));
            if (key == "path" && !value.empty())
            {
                config.path.emplace_back(value);
            }
            else if (key == "msystem")
            {
                config.msystem = value;
            }
        }
        return config;
    }

    std::string PrependPath(const std::vector<std::string>& first, std::string_view current, char separator)
    {
        std::vector<std::string> folders;
        std::vector<std::string> keys;
        const auto add = [&](std::string_view folder) {
            folder = Trim(folder);
            if (folder.empty())
            {
                return;
            }
            std::string key = FolderKey(folder);
            if (std::find(keys.begin(), keys.end(), key) == keys.end())
            {
                keys.push_back(std::move(key));
                folders.emplace_back(folder);
            }
        };
        for (const std::string& folder : first)
        {
            add(folder);
        }
        while (!current.empty())
        {
            const size_t end = current.find(separator);
            add(current.substr(0, end));
            current = end == std::string_view::npos ? std::string_view{} : current.substr(end + 1);
        }
        std::string joined;
        for (const std::string& folder : folders)
        {
            if (!joined.empty())
            {
                joined += separator;
            }
            joined += folder;
        }
        return joined;
    }
}
