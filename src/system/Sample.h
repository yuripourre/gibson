#pragma once

// What one reading of the machine holds.

#include "SystemMonitor.h"

#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace Gibson
{
    // One reading of the machine's counters. Two of them make a SystemSnapshot.
    struct SystemSample
    {
        // Microseconds on a monotonic clock.
        int64_t time{};
        double memTotal{}, memAvailable{}, swapTotal{}, swapFree{}, memPressure{}, cpuPressure{}, ioPressure{};
        uint64_t oomKills{};
        double packageTemp{};
        uint64_t throttles{};
        // Per row of /proc/stat ("cpu", then "cpu0"...): busy and total jiffies.
        std::vector<std::pair<uint64_t, uint64_t>> cpu;
        uint64_t rx{}, tx{};
        uint64_t activeOpens{}, passiveOpens{}, attemptFails{}, resets{}, retransSegs{}, outSegs{};
        std::vector<Socket> sockets;
        std::vector<int> listening;
        std::vector<int> exposed;
        struct LinkState
        {
            std::string name;
            bool up{};
            bool vpn{};
        };
        std::vector<LinkState> links;
        // Errors and drops, both ways, by interface.
        std::map<std::string, std::pair<uint64_t, uint64_t>> linkFaults;
        struct Mount
        {
            std::string path;
            // Block device name as /proc/diskstats has it ("nvme0n1p8", "dm-0").
            std::string device;
            double total, used;
        };
        std::vector<Mount> mounts;
        // Sectors read plus written, by block device name.
        std::map<std::string, uint64_t> sectors;
        // The user's app and session cgroups, by unit name.
        struct Unit
        {
            std::string name;
            uint64_t cpuUsec{};
            double memory{};
            int processes{};
            // The command in the foreground of a terminal slice, when every
            // one of its sessions is running that same command.
            std::string foreground{};
            // A picture found beside the process (an AppImage's .DirIcon, or
            // on Windows the program itself, whose icon is read from it).
            std::string iconFile{};
            // The app's id when the probe knows it (Windows: its program's
            // name); on Linux it comes from the unit's name instead.
            std::string desktopId{};
        };
        std::vector<Unit> units;
        struct Container
        {
            std::string id;
            std::string engine;
            std::string name;
            std::string image;
            uint64_t cpuUsec{};
            double memory{};
            int processes{};
        };
        std::vector<Container> containers;
        // Every system *.service, already joined with its file state.
        std::vector<SystemService> services;
        double vramUsed{};
        double vramTotal{};
        std::string vramName;
    };
}
