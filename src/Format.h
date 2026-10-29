#pragma once

#include <cstdio>
#include <string>

namespace Gibson
{
    // "12 kB", "3.4 GB": decimal units, two significant figures past 10.
    inline std::string FormatSize(double bytes)
    {
        const char* units[] = {"bytes", "kB", "MB", "GB", "TB"};
        int unit = 0;
        while (bytes >= 1000 && unit < 4)
        {
            bytes /= 1000;
            ++unit;
        }
        char text[32];
        if (unit == 0)
        {
            std::snprintf(text, sizeof(text), "%.0f bytes", bytes);
        }
        else
        {
            std::snprintf(text, sizeof(text), bytes < 10 ? "%.1f %s" : "%.0f %s", bytes, units[unit]);
        }
        return text;
    }

    inline std::string FormatRate(double bytesPerSecond)
    {
        return FormatSize(bytesPerSecond) + "/s";
    }

    // "45s", "12m", "3h 5m".
    inline std::string FormatDuration(double seconds)
    {
        const long s = static_cast<long>(seconds);
        if (s < 60)
        {
            return std::to_string(s) + "s";
        }
        if (s < 3600)
        {
            return std::to_string(s / 60) + "m";
        }
        return std::to_string(s / 3600) + "h " + std::to_string((s % 3600) / 60) + "m";
    }
}
