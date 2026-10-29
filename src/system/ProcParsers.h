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

    struct NetCounters
    {
        uint64_t rx{}, tx{};
        // Receive plus transmit.
        uint64_t errors{}, drops{};
    };
    // /proc/net/dev by interface, loopback included.
    std::map<std::string, NetCounters> ParseNetDevices(std::string_view text);

    struct TcpCounters
    {
        uint64_t activeOpens{}, passiveOpens{}, attemptFails{}, resets{};
        uint64_t retransSegs{}, outSegs{};
    };
    // /proc/net/snmp: the TCP connection and segment counters.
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
        // Listening on an address other machines can reach (not loopback).
        std::set<int> exposed;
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

    // A container's cgroup: "docker-<id>.scope" or "libpod-<id>.scope"
    // (not podman's "libpod-conmon-"); the engine and the id.
    std::optional<std::pair<std::string, std::string>> ContainerScope(std::string_view name);

    struct ContainerName
    {
        std::string id;
        std::string name;
        std::string image;
    };
    // Docker's GET /containers/json body: each container's id, name (without
    // the leading slash) and image. Only the fields needed, no JSON parser.
    std::vector<ContainerName> DockerNames(std::string_view json);
    // Podman's containers.json: ids, names, and the image name from the
    // escaped metadata when it is there.
    std::vector<ContainerName> PodmanNames(std::string_view json);

    // What to call the app in a unit of the user's manager:
    // "app-gnome-org.gnome.Software-3110.scope" → "Software",
    // "dbus-:1.2-org.gnome.Shell.CalendarServer@0.service" → "Shell.CalendarServer",
    // "app-gnome\x2dsession\x2dmanager.slice" → "gnome-session-manager".
    std::string AppName(std::string_view unit);

    // The snapshot between two samples: rates over the time between them,
    // levels from the later one. Units become apps by AppName, those with
    // the same name added up.
    SystemSnapshot Advance(const SystemSample& previous, const SystemSample& current);
}
