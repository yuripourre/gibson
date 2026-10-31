#pragma once

// Which network interfaces to talk on, and who counts as being on the same network.

#include <cstdint>
#include <string>
#include <vector>

namespace Gibson
{
    // An IPv4 interface, addresses as host-order numbers.
    struct Iface
    {
        std::string name;
        uint32_t address{};
        uint32_t netmask{};
        uint32_t broadcast{};
    };

    // `address` is on the network of one of `ifaces` (and is not our own address).
    bool OnLink(uint32_t address, const std::vector<Iface>& ifaces);
    bool IsOwnAddress(uint32_t address, const std::vector<Iface>& ifaces);

    // Interfaces that are up, can broadcast, and are not loopback or a VPN
    // (`includeLoopback` is for tests running several instances on one machine).
    std::vector<Iface> LocalInterfaces(bool includeLoopback);

    uint32_t ParseIpv4(const std::string& text);
    std::string FormatIpv4(uint32_t address);
}
