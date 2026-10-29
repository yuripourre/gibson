#pragma once

// Parsing /proc/meminfo and pressure stall information.

#include <string_view>

namespace Gibson
{
    struct MemInfo
    {
        double total{}, available{}, swapTotal{}, swapFree{};
    };

    // /proc/meminfo, in bytes.
    MemInfo ParseMeminfo(std::string_view text);
    // /proc/pressure/memory: the "some" avg10 percentage.
    double ParsePressure(std::string_view text);
}
