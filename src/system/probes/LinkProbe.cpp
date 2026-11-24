#include "LinkProbe.h"

#include "Text.h"

#include <algorithm>

namespace Gibson
{
    bool ShowLink(std::string_view name)
    {
        for (std::string_view hidden : {"lo", "veth", "docker", "br-", "virbr"})
        {
            if (name == hidden || (hidden != "lo" && name.starts_with(hidden)))
            {
                return false;
            }
        }
        return !name.empty();
    }

    bool IsVirtualAdapter(std::string_view name)
    {
        std::string lower(name);
        for (char& c : lower)
        {
            if (c >= 'A' && c <= 'Z')
            {
                c = static_cast<char>(c - 'A' + 'a');
            }
        }
        for (std::string_view part : {"vethernet", "hyper-v", "vmware", "virtualbox", "wsl", "docker", "loopback pseudo", "teredo", "isatap"})
        {
            if (lower.find(part) != std::string::npos)
            {
                return true;
            }
        }
        return false;
    }

    bool IsTunnelName(std::string_view name)
    {
        std::string lower(name);
        for (char& c : lower)
        {
            if (c >= 'A' && c <= 'Z')
            {
                c = static_cast<char>(c - 'A' + 'a');
            }
        }
        for (std::string_view prefix : {"tun", "wg", "tap", "ppp", "tailscale", "wintun", "wireguard", "vpn"})
        {
            if (lower.size() >= prefix.size() && lower.compare(0, prefix.size(), prefix) == 0)
            {
                return true;
            }
            if (prefix.size() > 3 && lower.find(prefix) != std::string::npos)
            {
                return true;
            }
        }
        return false;
    }

#if !defined(_WIN32) && !defined(__APPLE__)
    namespace
    {
        constexpr const char* Net = "/sys/class/net/";
        // What tun devices give as their link type: they have no link layer.
        constexpr uint64_t NoLinkLayer = 65534;
    }

    void LinkProbe::Read(SystemSample& sample)
    {
        for (const std::string& name : m_files.List(Net))
        {
            if (!ShowLink(name))
            {
                continue;
            }
            const std::string dir = Net + name + "/";
            const std::vector<std::string> state = Lines(m_files.Read(dir + "operstate"));
            const bool up = !state.empty() && (state.front() == "up" || state.front() == "unknown");
            const std::string uevent = m_files.Read(dir + "uevent");
            const bool vpn = uevent.find("DEVTYPE=wireguard") != std::string::npos || ToNumber(m_files.Read(dir + "type")) == NoLinkLayer;
            const bool wireless = uevent.find("DEVTYPE=wlan") != std::string::npos || m_files.Exists(dir + "wireless");
            sample.links.push_back({name, up, vpn, wireless});
        }
        std::sort(sample.links.begin(), sample.links.end(), [](const auto& a, const auto& b) { return a.name < b.name; });
    }
#endif
}
