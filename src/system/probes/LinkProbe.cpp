#include "LinkProbe.h"

#include "Text.h"

#include <algorithm>

namespace Gibson
{
    namespace
    {
        constexpr const char* Net = "/sys/class/net/";
        // What tun devices give as their link type: they have no link layer.
        constexpr uint64_t NoLinkLayer = 65534;
    }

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
            const bool vpn = m_files.Read(dir + "uevent").find("DEVTYPE=wireguard") != std::string::npos ||
                ToNumber(m_files.Read(dir + "type")) == NoLinkLayer;
            sample.links.push_back({name, up, vpn});
        }
        std::sort(sample.links.begin(), sample.links.end(), [](const auto& a, const auto& b) { return a.name < b.name; });
    }
}
