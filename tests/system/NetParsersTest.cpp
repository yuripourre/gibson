#include "NetParsers.h"

#include "ProcFixtures.h"

#include <gtest/gtest.h>

namespace Gibson
{
    using namespace ProcFixtures;

    TEST(ParseNetDev, SumsInterfacesButLoopback)
    {
        EXPECT_EQ(ParseNetDev(NetDev), (std::pair<uint64_t, uint64_t>{1300, 2400}));
    }

    TEST(ParseTcpSnmp, ReadsConnectionCounters)
    {
        const TcpCounters counters = ParseTcpSnmp(Snmp);
        EXPECT_EQ(counters.activeOpens, 1201u);
        EXPECT_EQ(counters.passiveOpens, 214u);
        EXPECT_EQ(counters.attemptFails, 44u);
        EXPECT_EQ(counters.resets, 71u);
        EXPECT_EQ(counters.outSegs, 4000u);
        EXPECT_EQ(counters.retransSegs, 120u);
    }

    TEST(ParseNetDevices, CountsErrorsAndDropsBothWays)
    {
        const auto devices = ParseNetDevices(NetDev);
        ASSERT_EQ(devices.size(), 3u);
        EXPECT_EQ(devices.at("eth0").rx, 1000u);
        EXPECT_EQ(devices.at("eth0").tx, 2000u);
        EXPECT_EQ(devices.at("eth0").errors, 5u);
        EXPECT_EQ(devices.at("eth0").drops, 5u);
        EXPECT_EQ(devices.at("wlan0").errors, 0u);
    }

    TEST(ParseAddress, ReadsIpv4)
    {
        const auto address = ParseAddress("22D8B85D:01BB", false);
        ASSERT_TRUE(address);
        EXPECT_EQ(address->address, "93.184.216.34");
        EXPECT_EQ(address->port, 443);
        EXPECT_FALSE(address->loopback);
        EXPECT_TRUE(ParseAddress("3500007F:0035", false)->loopback);
    }

    TEST(ParseAddress, ReadsIpv6AndMappedIpv4)
    {
        const auto any = ParseAddress("00000000000000000000000000000000:14EB", true);
        ASSERT_TRUE(any);
        EXPECT_EQ(any->address, "::");
        EXPECT_EQ(any->port, 5355);
        // ::1 is three zero words and then 1 in host order.
        EXPECT_TRUE(ParseAddress("00000000000000000000000001000000:0016", true)->loopback);
        // ::ffff:93.184.216.34
        const auto mapped = ParseAddress("0000000000000000FFFF000022D8B85D:01BB", true);
        ASSERT_TRUE(mapped);
        EXPECT_EQ(mapped->address, "93.184.216.34");
    }

    TEST(ParseAddress, RejectsGarbage)
    {
        EXPECT_FALSE(ParseAddress("nonsense", false));
        EXPECT_FALSE(ParseAddress("0000:0016", true));
    }

    TEST(ParseTcpTable, SortsListenersFromConnections)
    {
        TcpTable table;
        ParseTcpTable(Tcp, false, 512, table);
        EXPECT_EQ(table.listening, (std::set<int>{53, 8123}));
        // The resolver on 127.0.0.53 is local; 0.0.0.0:8123 is open to the network.
        EXPECT_EQ(table.exposed, (std::set<int>{8123}));
        // Established, connecting and incoming; not loopback, not TIME_WAIT.
        ASSERT_EQ(table.sockets.size(), 3u);
        EXPECT_EQ(table.sockets[0].remote, "93.184.216.34");
        EXPECT_EQ(table.sockets[0].remotePort, 443);
        EXPECT_TRUE(table.sockets[0].established);
        EXPECT_EQ(table.sockets[0].inode, 33333u);
        EXPECT_FALSE(table.sockets[1].established);
        EXPECT_EQ(table.sockets[1].remotePort, 22);
    }

    TEST(ParseTcpTable, KeepsEachListenersInodeAndUid)
    {
        TcpTable table;
        ParseTcpTable(Tcp, false, 512, table);
        ASSERT_EQ(table.listeners.size(), 2u);
        EXPECT_EQ(table.listeners[0].port, 53);
        EXPECT_EQ(table.listeners[0].inode, 11146u);
        EXPECT_EQ(table.listeners[0].uid, 193u);
        EXPECT_EQ(table.listeners[1].port, 8123);
        EXPECT_EQ(table.listeners[1].inode, 22222u);
        EXPECT_EQ(table.listeners[1].uid, 1000u);
    }

    TEST(ParseTcpTable, StopsAtTheCap)
    {
        TcpTable table;
        ParseTcpTable(Tcp, false, 1, table);
        EXPECT_EQ(table.sockets.size(), 1u);
        // Listeners still count.
        EXPECT_EQ(table.listening.size(), 2u);
    }

    TEST(MarkIncoming, FlagsConnectionsToListeningPorts)
    {
        TcpTable table;
        ParseTcpTable(Tcp, false, 512, table);
        MarkIncoming(table);
        EXPECT_TRUE(table.sockets[0].outgoing);
        EXPECT_FALSE(table.sockets[2].outgoing);
        EXPECT_EQ(table.sockets[2].localPort, 8123);
    }
}
