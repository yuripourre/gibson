#include "CpuParsers.h"

#include "Text.h"

namespace Gibson
{
    std::vector<std::pair<uint64_t, uint64_t>> ParseCpuStat(std::string_view text)
    {
        std::vector<std::pair<uint64_t, uint64_t>> rows;
        for (const std::string& line : Lines(text))
        {
            if (line.rfind("cpu", 0) != 0)
            {
                break;
            }
            const auto words = Words(line);
            uint64_t total = 0;
            uint64_t idle = 0;
            for (size_t i = 1; i < words.size() && i <= 8; ++i)
            {
                const uint64_t value = ToNumber(words[i]);
                total += value;
                // idle and iowait
                if (i == 4 || i == 5)
                {
                    idle += value;
                }
            }
            rows.emplace_back(total - idle, total);
        }
        return rows;
    }
}
