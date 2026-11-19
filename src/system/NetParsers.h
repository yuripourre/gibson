#pragma once

// Parsing /proc/net: interface counters, TCP counters and the TCP socket tables.

#include "Sample.h"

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
        // Every listening socket, with its inode and uid, to find who holds it.
        std::vector<ListenSocket> listeners;
    };
    // Adds the rows of /proc/net/tcp or tcp6 to `table`, up to `maxSockets` sockets.
    void ParseTcpTable(std::string_view text, bool v6, size_t maxSockets, TcpTable& table);
    // Connections to a port something listens on came in.
    void MarkIncoming(TcpTable& table);
}
