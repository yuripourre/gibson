#pragma once

#include "SystemMonitor.h"

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Gibson
{
    // One reading of the machine's counters. Two of them make a SystemSnapshot.
    struct SystemSample
    {
        // Microseconds on a monotonic clock.
        int64_t time{};
        double memTotal{}, memAvailable{}, swapTotal{}, swapFree{}, memPressure{};
        // Per row of /proc/stat ("cpu", then "cpu0"...): busy and total jiffies.
        std::vector<std::pair<uint64_t, uint64_t>> cpu;
        uint64_t rx{}, tx{};
        uint64_t activeOpens{}, passiveOpens{}, attemptFails{}, resets{};
        std::vector<Socket> sockets;
        std::vector<int> listening;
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
    };

    struct MemInfo
    {
        double total{}, available{}, swapTotal{}, swapFree{};
    };

    // /proc/meminfo, in bytes.
    MemInfo ParseMeminfo(std::string_view text);
    // /proc/pressure/memory: the "some" avg10 percentage.
    double ParsePressure(std::string_view text);
    // /proc/stat: busy and total jiffies for "cpu", then each core.
    std::vector<std::pair<uint64_t, uint64_t>> ParseCpuStat(std::string_view text);
    // /proc/net/dev: bytes received and sent over all interfaces but loopback.
    std::pair<uint64_t, uint64_t> ParseNetDev(std::string_view text);

    struct TcpCounters
    {
        uint64_t activeOpens{}, passiveOpens{}, attemptFails{}, resets{};
    };
    // /proc/net/snmp: the TCP connection counters.
    TcpCounters ParseTcpSnmp(std::string_view text);

    struct Address
    {
        std::string address;
        int port{};
        bool loopback{};
    };
    // "0100007F:0277" as /proc/net/tcp writes it; for IPv6, four host-order
    // words. IPv4-mapped IPv6 addresses come back as IPv4.
    std::optional<Address> ParseAddress(std::string_view text, bool v6);

    struct TcpTable
    {
        // Non-loopback sockets that are connected or connecting.
        std::vector<Socket> sockets;
        std::set<int> listening;
    };
    // Adds the rows of /proc/net/tcp or tcp6 to `table`, up to `maxSockets` sockets.
    void ParseTcpTable(std::string_view text, bool v6, size_t maxSockets, TcpTable& table);
    // Connections to a port something listens on came in.
    void MarkIncoming(TcpTable& table);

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

    // The snapshot between two samples: rates over the time between them,
    // levels from the later one.
    SystemSnapshot Advance(const SystemSample& previous, const SystemSample& current);
}
