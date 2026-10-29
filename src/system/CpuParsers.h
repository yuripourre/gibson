#pragma once

// Parsing /proc/stat.

#include <cstdint>
#include <string_view>
#include <utility>
#include <vector>

namespace Gibson
{
    // /proc/stat: busy and total jiffies for "cpu", then each core.
    std::vector<std::pair<uint64_t, uint64_t>> ParseCpuStat(std::string_view text);
}
