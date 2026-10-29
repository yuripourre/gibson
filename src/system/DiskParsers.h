#pragma once

// Parsing /proc/self/mounts and /proc/diskstats.

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace Gibson
{
    struct MountLine
    {
        std::string device;
        // Unescaped ("\040" is a space).
        std::string path;
    };
    // /proc/self/mounts, keeping only file systems on real disks.
    std::vector<MountLine> ParseMounts(std::string_view text);
    // /proc/diskstats: sectors read plus written, by device name.
    std::map<std::string, uint64_t> ParseDiskstats(std::string_view text);
}
