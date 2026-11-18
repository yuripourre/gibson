#include "probes/LinkProbe.h"

#include <gtest/gtest.h>

namespace Gibson
{
    TEST(IsVirtualAdapter, HidesHyperVAndWsl)
    {
        EXPECT_TRUE(IsVirtualAdapter("vEthernet (WSL)"));
        EXPECT_TRUE(IsVirtualAdapter("Hyper-V Virtual Ethernet Adapter"));
        EXPECT_FALSE(IsVirtualAdapter("Ethernet"));
        EXPECT_FALSE(IsVirtualAdapter("Wi-Fi"));
    }

    TEST(IsTunnelName, MatchesTunnelsAndVpns)
    {
        EXPECT_TRUE(IsTunnelName("tun0"));
        EXPECT_TRUE(IsTunnelName("wg0"));
        EXPECT_TRUE(IsTunnelName("Tailscale"));
        EXPECT_TRUE(IsTunnelName("WireGuard Tunnel"));
        EXPECT_FALSE(IsTunnelName("Ethernet"));
        EXPECT_FALSE(IsTunnelName("wlan0"));
    }
}
