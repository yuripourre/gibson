#include "Net.h"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#endif

#include <cstring>

namespace Gibson
{
    namespace
    {
#ifndef _WIN32
        constexpr uint32_t LoopbackBroadcast = 0x7fffffff;
        bool IsVpn(const char* name)
        {
            return std::strncmp(name, "tun", 3) == 0 || std::strncmp(name, "wg", 2) == 0 || std::strncmp(name, "tap", 3) == 0 ||
                   std::strncmp(name, "ppp", 3) == 0 || std::strncmp(name, "tailscale", 9) == 0;
        }
#endif
    }

    bool OnLink(uint32_t address, const std::vector<Iface>& ifaces)
    {
        for (const Iface& iface : ifaces)
        {
            if ((address & iface.netmask) == (iface.address & iface.netmask))
            {
                return true;
            }
        }
        return false;
    }

    bool IsOwnAddress(uint32_t address, const std::vector<Iface>& ifaces)
    {
        for (const Iface& iface : ifaces)
        {
            if (iface.address == address)
            {
                return true;
            }
        }
        return false;
    }

#ifndef _WIN32
    std::vector<Iface> LocalInterfaces(bool includeLoopback)
    {
        std::vector<Iface> result;
        ifaddrs* list = nullptr;
        if (getifaddrs(&list) != 0)
        {
            return result;
        }
        for (ifaddrs* entry = list; entry != nullptr; entry = entry->ifa_next)
        {
            if (entry->ifa_addr == nullptr || entry->ifa_addr->sa_family != AF_INET || (entry->ifa_flags & IFF_UP) == 0)
            {
                continue;
            }
            const bool loopback = (entry->ifa_flags & IFF_LOOPBACK) != 0;
            if (loopback ? !includeLoopback : ((entry->ifa_flags & IFF_BROADCAST) == 0 || IsVpn(entry->ifa_name)))
            {
                continue;
            }
            Iface iface;
            iface.name = entry->ifa_name;
            iface.address = ntohl(reinterpret_cast<sockaddr_in*>(entry->ifa_addr)->sin_addr.s_addr);
            iface.netmask = entry->ifa_netmask ? ntohl(reinterpret_cast<sockaddr_in*>(entry->ifa_netmask)->sin_addr.s_addr) : 0xffffff00u;
            iface.broadcast = loopback ? LoopbackBroadcast : (iface.address & iface.netmask) | ~iface.netmask;
            result.push_back(std::move(iface));
        }
        freeifaddrs(list);
        return result;
    }
#endif

    uint32_t ParseIpv4(const std::string& text)
    {
        in_addr address{};
        if (inet_pton(AF_INET, text.c_str(), &address) != 1)
        {
            return 0;
        }
        return ntohl(address.s_addr);
    }

    std::string FormatIpv4(uint32_t address)
    {
        char text[INET_ADDRSTRLEN];
        in_addr in{};
        in.s_addr = htonl(address);
        inet_ntop(AF_INET, &in, text, sizeof(text));
        return text;
    }
}
