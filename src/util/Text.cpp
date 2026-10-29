#include "Text.h"

#include <glib.h>

#include <cctype>
#include <cstdlib>

namespace Gibson
{
    std::string ReadText(const std::string& path)
    {
        g_autofree char* contents = nullptr;
        if (!g_file_get_contents(path.c_str(), &contents, nullptr, nullptr))
        {
            return {};
        }
        return contents;
    }

    std::vector<std::string> Lines(std::string_view text)
    {
        std::vector<std::string> lines;
        size_t at = 0;
        while (at < text.size())
        {
            const size_t end = text.find('\n', at);
            if (end == std::string_view::npos)
            {
                lines.emplace_back(text.substr(at));
                break;
            }
            lines.emplace_back(text.substr(at, end - at));
            at = end + 1;
        }
        return lines;
    }

    std::vector<std::string> Words(std::string_view line)
    {
        std::vector<std::string> words;
        size_t at = 0;
        while (at < line.size())
        {
            while (at < line.size() && std::isspace(static_cast<unsigned char>(line[at])))
            {
                ++at;
            }
            const size_t start = at;
            while (at < line.size() && !std::isspace(static_cast<unsigned char>(line[at])))
            {
                ++at;
            }
            if (at > start)
            {
                words.emplace_back(line.substr(start, at - start));
            }
        }
        return words;
    }

    uint64_t ValueOf(std::string_view text, std::string_view key)
    {
        for (const std::string& line : Lines(text))
        {
            if (line.size() > key.size() && std::string_view(line).substr(0, key.size()) == key && line[key.size()] == ' ')
            {
                return ToNumber(std::string_view(line).substr(key.size() + 1));
            }
        }
        return 0;
    }

    uint64_t ToNumber(std::string_view text)
    {
        while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front())))
        {
            text.remove_prefix(1);
        }
        uint64_t value = 0;
        for (char c : text)
        {
            if (c < '0' || c > '9')
            {
                break;
            }
            value = value * 10 + static_cast<uint64_t>(c - '0');
        }
        return value;
    }
}
