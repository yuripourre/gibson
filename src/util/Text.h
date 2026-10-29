#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace Gibson
{
    // The whole file, or empty when it cannot be read.
    std::string ReadText(const std::string& path);

    std::vector<std::string> Lines(std::string_view text);
    // Split on runs of whitespace.
    std::vector<std::string> Words(std::string_view line);

    // The number on the "key value" line for `key` (as in cgroup's memory.stat
    // and cpu.stat), or 0 when there is none.
    uint64_t ValueOf(std::string_view text, std::string_view key);

    // The unsigned number at the start of `text` (after any spaces), or 0.
    uint64_t ToNumber(std::string_view text);
}
