#pragma once

// Small helpers every part of the share package needs.

#include <glib.h>

#include <cstdint>
#include <cstdlib>
#include <string>

namespace Gibson
{
    constexpr double MicrosecondsPerSecond = 1e6;

    // Wall-clock seconds.
    inline double Now()
    {
        return static_cast<double>(g_get_real_time()) / MicrosecondsPerSecond;
    }

    // A decimal number from the wire, or 0 when it is not one.
    inline uint64_t Number(const std::string& text)
    {
        constexpr int Decimal = 10;
        char* end = nullptr;
        const unsigned long long value = std::strtoull(text.c_str(), &end, Decimal);
        return end == text.c_str() || *end != '\0' ? 0 : value;
    }
}
