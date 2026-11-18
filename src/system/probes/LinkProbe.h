#pragma once

#include "Probe.h"

#include <string_view>

namespace Gibson
{
    // Interfaces not worth a post: loopback, bridges and container plumbing.
    bool ShowLink(std::string_view name);

    // Hyper-V, WSL, Docker and the other virtual adapters Windows enumerates.
    bool IsVirtualAdapter(std::string_view name);

    // A tunnel or VPN interface name (tun, wg, tailscale, wintun, ...).
    bool IsTunnelName(std::string_view name);

    // Each interface worth showing: up or down, and whether it is a VPN
    // (WireGuard, or a tun device) (/sys/class/net).
    class LinkProbe : public Probe
    {
    public:
        explicit LinkProbe(const HostFiles& files)
            : m_files{files}
        {
        }
        void Read(SystemSample& sample) override;

    private:
        const HostFiles& m_files;
    };
}
