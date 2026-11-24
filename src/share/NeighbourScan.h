#pragma once

// Finding the devices on the local network (Show Network Devices): the
// kernel's neighbour table, a gentle sweep that fills it, and names and
// makers for what is in it. Blocking calls, for the feed's own thread.

#include "NeighbourParsers.h"

#include <functional>
#include <map>
#include <string>
#include <vector>

namespace Gibson
{
    struct NeighbourTable
    {
        std::vector<NeighbourEntry> entries;
        std::vector<uint32_t> gateways;
    };

    // The IPv4 neighbour table and the default gateways: /proc/net/arp and
    // /proc/net/route on Linux, GetIpNetTable2 and GetIpForwardTable2 on Windows.
    NeighbourTable ReadNeighbourTable();

    // One empty UDP datagram to the discard port (9) of each of `targets`,
    // `perSecond` a second, until `stop` says so. The kernel has to find each
    // address's MAC to send it, which puts every device that answers ARP in
    // the neighbour table; nothing listens on that port, and nothing else is sent.
    void SendDiscardProbes(const std::vector<uint32_t>& targets, int perSecond, const std::function<bool()>& stop);

    // A name for `address`: reverse DNS (a router often knows its DHCP
    // clients), else an mDNS reverse lookup; empty when neither says.
    std::string LookUpName(uint32_t address);

    // The makers of these MAC prefixes ("aa:bb:cc"), from hwdata's oui.txt
    // (none on Windows, which has no such list).
    std::map<std::string, std::string> LookUpVendors(const std::vector<std::string>& prefixes);
}
