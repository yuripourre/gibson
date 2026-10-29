#include "MemoryParsers.h"

#include "Text.h"

#include <cstdlib>
#include <string>

namespace Gibson
{
    MemInfo ParseMeminfo(std::string_view text)
    {
        MemInfo info;
        for (const std::string& line : Lines(text))
        {
            const auto words = Words(line);
            if (words.size() < 2)
            {
                continue;
            }
            const double bytes = std::strtod(words[1].c_str(), nullptr) * 1024;
            if (words[0] == "MemTotal:")
            {
                info.total = bytes;
            }
            else if (words[0] == "MemAvailable:")
            {
                info.available = bytes;
            }
            else if (words[0] == "SwapTotal:")
            {
                info.swapTotal = bytes;
            }
            else if (words[0] == "SwapFree:")
            {
                info.swapFree = bytes;
            }
        }
        return info;
    }

    double ParsePressure(std::string_view text)
    {
        const size_t avg = text.find("avg10=");
        return avg == std::string_view::npos ? 0 : std::strtod(std::string(text.substr(avg + 6)).c_str(), nullptr);
    }
}
