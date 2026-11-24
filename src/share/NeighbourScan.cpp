#include "NeighbourScan.h"

#include "probes/LinkProbe.h"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <netioapi.h>

#include "WinPort.h"
#else
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <gio/gio.h>
#include <gio/gnetworking.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <thread>

namespace Gibson
{
    namespace
    {
        constexpr uint16_t DiscardPort = 9;
        constexpr uint16_t MdnsPort = 5353;
        constexpr const char* MdnsGroup = "224.0.0.251";
        constexpr int MdnsWaitMs = 700;
        constexpr size_t MaxPacketBytes = 9000;
        constexpr const char* OuiFiles[] = {"/usr/share/hwdata/oui.txt", "/usr/share/misc/oui.txt"};

#ifdef _WIN32
        using Socket = SOCKET;
        constexpr Socket NoSocket = INVALID_SOCKET;
        void CloseSocket(Socket s) { closesocket(s); }
#else
        using Socket = int;
        constexpr Socket NoSocket = -1;
        void CloseSocket(Socket s) { close(s); }
#endif

        // A UDP socket, closed when it goes.
        struct Udp
        {
            Socket fd{NoSocket};
            Udp()
            {
                // Winsock needs starting; GLib does it once, and nothing on other systems.
                g_networking_init();
                fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
            }
            ~Udp()
            {
                if (fd != NoSocket)
                {
                    CloseSocket(fd);
                }
            }
            Udp(const Udp&) = delete;
            Udp& operator=(const Udp&) = delete;
        };

        sockaddr_in Ipv4(uint32_t address, uint16_t port)
        {
            sockaddr_in to{};
            to.sin_family = AF_INET;
            to.sin_port = htons(port);
            to.sin_addr.s_addr = htonl(address);
            return to;
        }

        bool WaitReadable(Socket fd, int ms)
        {
#ifdef _WIN32
            fd_set set;
            FD_ZERO(&set);
            FD_SET(fd, &set);
            timeval wait{ms / 1000, (ms % 1000) * 1000};
            return select(0, &set, nullptr, nullptr, &wait) > 0;
#else
            pollfd poll{fd, POLLIN, 0};
            return ::poll(&poll, 1, ms) > 0;
#endif
        }

        std::string ReverseDns(uint32_t address)
        {
            const sockaddr_in at = Ipv4(address, 0);
            char host[NI_MAXHOST] = {};
            if (getnameinfo(reinterpret_cast<const sockaddr*>(&at), sizeof at, host, sizeof host, nullptr, 0, NI_NAMEREQD) != 0)
            {
                return {};
            }
            return ShortHostName(host);
        }

        std::string MdnsReverse(uint32_t address)
        {
            Udp udp;
            if (udp.fd == NoSocket)
            {
                return {};
            }
            const uint16_t id = static_cast<uint16_t>(g_random_int_range(1, 0xffff));
            const std::string query = MdnsReverseQuery(address, id);
            sockaddr_in group = Ipv4(0, MdnsPort);
            inet_pton(AF_INET, MdnsGroup, &group.sin_addr);
            if (sendto(udp.fd, query.data(), static_cast<int>(query.size()), 0, reinterpret_cast<const sockaddr*>(&group), sizeof group) < 0)
            {
                return {};
            }
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(MdnsWaitMs);
            std::string packet(MaxPacketBytes, '\0');
            while (true)
            {
                const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()).count();
                if (left <= 0 || !WaitReadable(udp.fd, static_cast<int>(left)))
                {
                    return {};
                }
                const auto got = recv(udp.fd, packet.data(), static_cast<int>(packet.size()), 0);
                if (got <= 0)
                {
                    return {};
                }
                const std::string name = ParsePtrAnswer(std::string_view(packet.data(), static_cast<size_t>(got)), id);
                if (!name.empty())
                {
                    return ShortHostName(name);
                }
            }
        }

#ifndef _WIN32
        std::string ReadFile(const char* path)
        {
            g_autofree char* text = nullptr;
            gsize size = 0;
            return g_file_get_contents(path, &text, &size, nullptr) ? std::string(text, size) : std::string();
        }
#endif
    }

    NeighbourTable ReadNeighbourTable()
    {
        NeighbourTable table;
#ifdef _WIN32
        PMIB_IPNET_TABLE2 neighbours = nullptr;
        if (GetIpNetTable2(AF_INET, &neighbours) == NO_ERROR && neighbours != nullptr)
        {
            for (ULONG i = 0; i < neighbours->NumEntries; ++i)
            {
                const MIB_IPNET_ROW2& row = neighbours->Table[i];
                const bool known = row.State == NlnsReachable || row.State == NlnsStale || row.State == NlnsDelay || row.State == NlnsProbe;
                if (!known || row.PhysicalAddressLength != 6)
                {
                    continue;
                }
                char mac[18];
                std::snprintf(mac, sizeof mac, "%02x:%02x:%02x:%02x:%02x:%02x", row.PhysicalAddress[0], row.PhysicalAddress[1], row.PhysicalAddress[2],
                    row.PhysicalAddress[3], row.PhysicalAddress[4], row.PhysicalAddress[5]);
                if (std::string(mac) == "00:00:00:00:00:00" || std::string(mac) == "ff:ff:ff:ff:ff:ff")
                {
                    continue;
                }
                wchar_t alias[IF_MAX_STRING_SIZE + 1] = {};
                ConvertInterfaceLuidToAlias(&row.InterfaceLuid, alias, IF_MAX_STRING_SIZE);
                table.entries.push_back({ntohl(row.Address.Ipv4.sin_addr.s_addr), mac, Narrow(alias)});
            }
            FreeMibTable(neighbours);
        }
        PMIB_IPFORWARD_TABLE2 routes = nullptr;
        if (GetIpForwardTable2(AF_INET, &routes) == NO_ERROR && routes != nullptr)
        {
            for (ULONG i = 0; i < routes->NumEntries; ++i)
            {
                const MIB_IPFORWARD_ROW2& row = routes->Table[i];
                const uint32_t hop = ntohl(row.NextHop.Ipv4.sin_addr.s_addr);
                if (row.DestinationPrefix.PrefixLength == 0 && hop != 0 &&
                    std::find(table.gateways.begin(), table.gateways.end(), hop) == table.gateways.end())
                {
                    table.gateways.push_back(hop);
                }
            }
            FreeMibTable(routes);
        }
#else
        table.entries = ParseArpTable(ReadFile("/proc/net/arp"));
        table.gateways = ParseDefaultGateways(ReadFile("/proc/net/route"));
#endif
        // Not the containers' and VMs' bridges: the devices of the real network only.
        std::erase_if(table.entries, [](const NeighbourEntry& entry) { return !ShowLink(entry.iface); });
        return table;
    }

    void SendDiscardProbes(const std::vector<uint32_t>& targets, int perSecond, const std::function<bool()>& stop)
    {
        Udp udp;
        if (udp.fd == NoSocket || perSecond <= 0)
        {
            return;
        }
        const auto gap = std::chrono::milliseconds(1000 / perSecond);
        for (const uint32_t address : targets)
        {
            if (stop())
            {
                return;
            }
            const sockaddr_in to = Ipv4(address, DiscardPort);
            // An empty datagram: the kernel still resolves the address first.
            sendto(udp.fd, "", 0, 0, reinterpret_cast<const sockaddr*>(&to), sizeof to);
            std::this_thread::sleep_for(gap);
        }
    }

    std::string LookUpName(uint32_t address)
    {
        std::string name = ReverseDns(address);
        if (name.empty())
        {
            name = MdnsReverse(address);
        }
        return name;
    }

    std::map<std::string, std::string> LookUpVendors(const std::vector<std::string>& prefixes)
    {
        std::map<std::string, std::string> vendors;
#ifndef _WIN32
        if (prefixes.empty())
        {
            return vendors;
        }
        for (const char* path : OuiFiles)
        {
            const std::string text = ReadFile(path);
            if (text.empty())
            {
                continue;
            }
            for (auto& [prefix, vendor] : FindOuiVendors(text, prefixes))
            {
                vendors[prefix] = std::move(vendor);
            }
            break;
        }
#else
        (void)prefixes;
        (void)OuiFiles;
#endif
        return vendors;
    }
}
