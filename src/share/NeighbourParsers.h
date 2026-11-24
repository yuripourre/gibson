#pragma once

// The plain parts of finding what is around this computer: reading the
// neighbour and route tables, naming a MAC's maker, the addresses a sweep
// touches, the mDNS reverse lookup's packets, and Wi-Fi access points taken
// together by network. No sockets or files here, so all of it is tested.

#include "Neighbours.h"
#include "Net.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Gibson
{
    // A complete entry of /proc/net/arp: address, MAC, interface.
    struct NeighbourEntry
    {
        uint32_t address{};
        std::string mac;
        std::string iface;
        bool operator==(const NeighbourEntry&) const = default;
    };
    // The complete entries (flags 0x2) of /proc/net/arp; incomplete ones and
    // all-zero MACs are left out.
    std::vector<NeighbourEntry> ParseArpTable(std::string_view text);

    // The default gateways in /proc/net/route (destination 0, gateway set).
    std::vector<uint32_t> ParseDefaultGateways(std::string_view text);

    // "AA-BB-CC" lowercased with colons ("aa:bb:cc"): a MAC's first three bytes.
    std::string MacPrefix(std::string_view mac);
    // Set by a device that makes its MAC up (phones do, per network).
    bool IsLocallyAdministered(std::string_view mac);
    // The vendor of each prefix in `prefixes` found in `ouiText` (hwdata's
    // oui.txt: "00-1A-11   (hex)\t\tGoogle, Inc."), as (prefix, vendor) pairs.
    std::vector<std::pair<std::string, std::string>> FindOuiVendors(std::string_view ouiText, const std::vector<std::string>& prefixes);

    // Subnets bigger than this are not swept (a /22 at most).
    inline constexpr uint32_t MaxSweepHosts = 1024;
    // The addresses a sweep of `iface` touches: every host of its subnet but
    // its own; none when the subnet is bigger than MaxSweepHosts, or a /31 or /32.
    std::vector<uint32_t> SweepTargets(const Iface& iface);

    // A legacy unicast mDNS query (RFC 6762 6.7) for the PTR record of
    // `address` ("4.3.2.1.in-addr.arpa"), with `id`.
    std::string MdnsReverseQuery(uint32_t address, uint16_t id);
    // The name in the first PTR answer of an mDNS (or DNS) reply with `id`,
    // without the ".local." at the end; empty when there is none.
    std::string ParsePtrAnswer(std::string_view packet, uint16_t id);
    // "phone.local." or "phone.lan" as a name to show: "phone"; empty for
    // systemd-resolved's own "_gateway" and "_outbound".
    std::string ShortHostName(std::string_view name);

    // One access point, as NetworkManager or Windows tell it.
    struct AccessPoint
    {
        std::string ssid;
        int strength{};
        int frequency{};
        std::string security;
        bool active{};
        // The interface that sees it.
        std::string iface{};
    };
    // NetworkManager's 802.11 flags as a word: "Open", "WEP", "WPA", "WPA2", "WPA3", "WPA2/WPA3".
    std::string NmSecurity(uint32_t flags, uint32_t wpaFlags, uint32_t rsnFlags);
    // Access points taken together by name: the strongest's strength and
    // frequency, connected when any is the active one, at most `max`: the one
    // this computer is on first, then the named ones, then the hidden, each
    // strongest first. A nameless one is "(hidden)", and hidden ones are not merged.
    std::vector<WifiNetwork> MergeAccessPoints(const std::vector<AccessPoint>& points, size_t max);
}
