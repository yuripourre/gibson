// IPv4 interfaces from GetAdaptersAddresses. OnLink and the address parsers stay in Net.cpp.

#include "Net.h"

#include "probes/LinkProbe.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>

#include "WinPort.h"

namespace Gibson
{
    namespace
    {
        constexpr uint32_t LoopbackBroadcast = 0x7fffffff;
        constexpr ULONG AddressBufferBytes = 16 * 1024;

        uint32_t MaskFromPrefix(ULONG prefix)
        {
            if (prefix == 0)
            {
                return 0;
            }
            if (prefix >= 32)
            {
                return 0xffffffffu;
            }
            return 0xffffffffu << (32 - prefix);
        }
    }

    std::vector<Iface> LocalInterfaces(bool includeLoopback)
    {
        std::vector<Iface> result;
        ULONG size = AddressBufferBytes;
        std::vector<char> buffer(size);
        auto* addresses = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data());
        const ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
        ULONG status = GetAdaptersAddresses(AF_INET, flags, nullptr, addresses, &size);
        if (status == ERROR_BUFFER_OVERFLOW)
        {
            buffer.resize(size);
            addresses = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data());
            status = GetAdaptersAddresses(AF_INET, flags, nullptr, addresses, &size);
        }
        if (status != NO_ERROR)
        {
            return result;
        }
        for (IP_ADAPTER_ADDRESSES* adapter = addresses; adapter != nullptr; adapter = adapter->Next)
        {
            if (adapter->OperStatus != IfOperStatusUp)
            {
                continue;
            }
            const bool loopback = adapter->IfType == IF_TYPE_SOFTWARE_LOOPBACK;
            const std::string name = Narrow(adapter->FriendlyName);
            if (loopback ? !includeLoopback : (IsTunnelName(name) || IsVirtualAdapter(name) || !ShowLink(name)))
            {
                continue;
            }
            for (IP_ADAPTER_UNICAST_ADDRESS* unicast = adapter->FirstUnicastAddress; unicast != nullptr; unicast = unicast->Next)
            {
                if (unicast->Address.lpSockaddr == nullptr || unicast->Address.lpSockaddr->sa_family != AF_INET)
                {
                    continue;
                }
                Iface iface;
                iface.name = name;
                iface.address = ntohl(reinterpret_cast<sockaddr_in*>(unicast->Address.lpSockaddr)->sin_addr.s_addr);
                iface.netmask = MaskFromPrefix(unicast->OnLinkPrefixLength);
                iface.broadcast = loopback ? LoopbackBroadcast : (iface.address & iface.netmask) | ~iface.netmask;
                result.push_back(std::move(iface));
            }
        }
        return result;
    }
}
