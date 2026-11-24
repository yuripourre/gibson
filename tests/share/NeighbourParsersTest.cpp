#include "NeighbourParsers.h"

#include <gtest/gtest.h>

#include <algorithm>

namespace Gibson
{
    TEST(Neighbours, TheArpTableKeepsOnlyCompleteEntries)
    {
        const std::string arp = "IP address       HW type     Flags       HW address            Mask     Device\n"
                                "192.168.50.94    0x1         0x2         8A:55:DC:FD:10:90     *        wlp44s0f0\n"
                                "192.168.50.7     0x1         0x0         00:00:00:00:00:00     *        wlp44s0f0\n"
                                "192.168.50.230   0x1         0x2         ae:5e:47:75:8f:b6     *        wlp44s0f0\n"
                                "10.0.0.9         0x1         0x6         00:00:00:00:00:00     *        eth0\n"
                                "garbage\n";
        const auto entries = ParseArpTable(arp);
        ASSERT_EQ(entries.size(), 2u);
        EXPECT_EQ(entries[0], (NeighbourEntry{ParseIpv4("192.168.50.94"), "8a:55:dc:fd:10:90", "wlp44s0f0"}));
        EXPECT_EQ(entries[1].address, ParseIpv4("192.168.50.230"));
        EXPECT_TRUE(ParseArpTable("").empty());
    }

    TEST(Neighbours, TheDefaultGatewayComesFromTheRouteTable)
    {
        const std::string route = "Iface\tDestination\tGateway \tFlags\tRefCnt\tUse\tMetric\tMask\t\tMTU\tWindow\tIRTT\n"
                                  "wlp44s0f0\t00000000\t0132A8C0\t0003\t0\t0\t600\t00000000\t0\t0\t0\n"
                                  "docker0\t000011AC\t00000000\t0001\t0\t0\t0\t0000FFFF\t0\t0\t0\n"
                                  "eth0\t00000000\t0132A8C0\t0003\t0\t0\t100\t00000000\t0\t0\t0\n";
        EXPECT_EQ(ParseDefaultGateways(route), std::vector<uint32_t>{ParseIpv4("192.168.50.1")});
    }

    TEST(Neighbours, AMacsMakerComesFromItsPrefixUnlessItIsMadeUp)
    {
        EXPECT_EQ(MacPrefix("B8:27:EB:12:34:56"), "b8:27:eb");
        EXPECT_EQ(MacPrefix("B8-27-EB"), "b8:27:eb");
        EXPECT_TRUE(IsLocallyAdministered("8a:55:dc:fd:10:90"));
        EXPECT_TRUE(IsLocallyAdministered("ae:5e:47:75:8f:b6"));
        EXPECT_FALSE(IsLocallyAdministered("b8:27:eb:12:34:56"));
        const std::string oui = "OUI/MA-L\t\t\tOrganization\n"
                                "B8-27-EB   (hex)\t\tRaspberry Pi Foundation\n"
                                "B827EB     (base 16)\t\tRaspberry Pi Foundation\n"
                                "\t\t\t\tMitchell Wood House\n"
                                "28-6F-B9   (hex)\t\tNokia Shanghai Bell Co., Ltd.\n";
        const auto vendors = FindOuiVendors(oui, {"b8:27:eb", "00:11:22"});
        ASSERT_EQ(vendors.size(), 1u);
        EXPECT_EQ(vendors[0], (std::pair<std::string, std::string>{"b8:27:eb", "Raspberry Pi Foundation"}));
        EXPECT_TRUE(FindOuiVendors(oui, {}).empty());
    }

    TEST(Neighbours, ASweepTouchesEveryOtherHostOfASmallSubnetOnly)
    {
        const Iface home{"wlan0", ParseIpv4("192.168.50.17"), ParseIpv4("255.255.255.0"), ParseIpv4("192.168.50.255")};
        const auto targets = SweepTargets(home);
        ASSERT_EQ(targets.size(), 253u);
        EXPECT_EQ(targets.front(), ParseIpv4("192.168.50.1"));
        EXPECT_EQ(targets.back(), ParseIpv4("192.168.50.254"));
        EXPECT_EQ(std::count(targets.begin(), targets.end(), home.address), 0);
        // A /22 is the biggest swept; a /21, a /31 and a /32 are not.
        EXPECT_EQ(SweepTargets({"e", ParseIpv4("10.0.4.1"), ParseIpv4("255.255.252.0"), 0}).size(), 1021u);
        EXPECT_TRUE(SweepTargets({"e", ParseIpv4("10.0.8.1"), ParseIpv4("255.255.248.0"), 0}).empty());
        EXPECT_TRUE(SweepTargets({"e", ParseIpv4("10.0.0.1"), ParseIpv4("255.255.255.254"), 0}).empty());
        EXPECT_TRUE(SweepTargets({"e", ParseIpv4("10.0.0.1"), ParseIpv4("255.255.255.255"), 0}).empty());
    }

    TEST(Neighbours, TheMdnsReverseLookupAsksForThePtrAndReadsTheName)
    {
        const std::string query = MdnsReverseQuery(ParseIpv4("192.168.50.94"), 0x1234);
        // Header: id, flags 0, one question.
        EXPECT_EQ(query.substr(0, 6), std::string("\x12\x34\x00\x00\x00\x01", 6));
        EXPECT_NE(query.find(std::string("\x02" "94\x02" "50\x03" "168\x03" "192\x07" "in-addr\x04" "arpa\x00", 29)), std::string::npos);
        EXPECT_EQ(query.substr(query.size() - 4), std::string("\x00\x0c\x00\x01", 4));

        // The reply: the question echoed, then a PTR answer whose name points back into it.
        std::string reply = std::string("\x12\x34\x84\x00\x00\x01\x00\x01\x00\x00\x00\x00", 12) + query.substr(12);
        reply += std::string("\xc0\x0c\x00\x0c\x80\x01\x00\x00\x00\x78", 10);
        const std::string target = std::string("\x0b" "pixel-phone\x05" "local\x00", 19);
        reply += std::string("\x00", 1) + static_cast<char>(target.size()) + target;
        EXPECT_EQ(ParsePtrAnswer(reply, 0x1234), "pixel-phone");
        EXPECT_EQ(ParsePtrAnswer(reply, 0x4321), "");
        EXPECT_EQ(ParsePtrAnswer(reply.substr(0, reply.size() - 5), 0x1234), "");
        // A pointer loop is refused, not followed for ever.
        std::string loop = std::string("\x12\x34\x84\x00\x00\x00\x00\x01\x00\x00\x00\x00", 12) + std::string("\xc0\x0c", 2);
        EXPECT_EQ(ParsePtrAnswer(loop, 0x1234), "");
        EXPECT_EQ(ShortHostName("printer.lan."), "printer");
        EXPECT_EQ(ShortHostName("nas.local"), "nas");
        EXPECT_EQ(ShortHostName("router.example.com"), "router.example.com");
        EXPECT_EQ(ShortHostName("_gateway"), "");
    }

    TEST(Wifi, SecurityFollowsNetworkManagersFlags)
    {
        EXPECT_EQ(NmSecurity(0, 0, 0), "Open");
        EXPECT_EQ(NmSecurity(1, 0, 0), "WEP");
        EXPECT_EQ(NmSecurity(1, 0x100, 0), "WPA");
        EXPECT_EQ(NmSecurity(1, 0, 0x100), "WPA2");
        EXPECT_EQ(NmSecurity(1, 0, 0x400), "WPA3");
        EXPECT_EQ(NmSecurity(1, 0, 0x500), "WPA2/WPA3");
        EXPECT_EQ(NmSecurity(0, 0, 0x800), "WPA3");
    }

    TEST(Wifi, BandsAndChannelsComeFromTheFrequency)
    {
        EXPECT_EQ(WifiBand(2437), "2.4 GHz");
        EXPECT_EQ(WifiChannel(2437), 6);
        EXPECT_EQ(WifiChannel(2484), 14);
        EXPECT_EQ(WifiBand(5180), "5 GHz");
        EXPECT_EQ(WifiChannel(5180), 36);
        EXPECT_EQ(WifiBand(5955), "6 GHz");
        EXPECT_EQ(WifiChannel(5955), 1);
        EXPECT_EQ(WifiBand(0), "");
        EXPECT_EQ(WifiChannel(0), 0);
    }

    TEST(Wifi, AccessPointsOfOneNetworkAreOneAndTheOneYouAreOnComesFirst)
    {
        const std::vector<AccessPoint> points{
            {"Neighbour", 80, 2412, "WPA2", false},
            {"Home", 40, 2437, "WPA2", false},
            {"Home", 65, 5180, "WPA2/WPA3", true, "wlan0"},
            {"", 30, 2462, "WPA2", false},
            {"", 20, 2462, "Open", false},
            {"Cafe", 120, 2412, "Open", false},
        };
        const auto networks = MergeAccessPoints(points, 16);
        ASSERT_EQ(networks.size(), 5u);
        EXPECT_EQ(networks[0].ssid, "Home");
        EXPECT_TRUE(networks[0].connected);
        EXPECT_EQ(networks[0].iface, "wlan0");
        EXPECT_EQ(networks[1].iface, "");
        EXPECT_EQ(networks[0].accessPoints, 2);
        EXPECT_EQ(networks[0].strength, 65);
        EXPECT_EQ(networks[0].frequency, 5180);
        EXPECT_EQ(networks[0].security, "WPA2/WPA3");
        // Then the named by strength, clamped, then the hidden, each on its own.
        EXPECT_EQ(networks[1].ssid, "Cafe");
        EXPECT_EQ(networks[1].strength, 100);
        EXPECT_EQ(networks[2].ssid, "Neighbour");
        EXPECT_EQ(networks[3].ssid, "(hidden)");
        EXPECT_EQ(networks[4].ssid, "(hidden)");
        EXPECT_EQ(MergeAccessPoints(points, 2).size(), 2u);
    }
}
