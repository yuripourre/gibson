#include "FillTrend.h"
#include "ProcParsers.h"
#include "Sensors.h"

#include <gtest/gtest.h>

namespace Gibson
{
    namespace
    {
        constexpr const char* Meminfo = "MemTotal:       16000000 kB\n"
                                        "MemFree:         1000000 kB\n"
                                        "MemAvailable:    6000000 kB\n"
                                        "SwapTotal:       8000000 kB\n"
                                        "SwapFree:        7000000 kB\n";

        constexpr const char* Stat = "cpu  100 0 50 800 50 0 0 0 0 0\n"
                                     "cpu0 60 0 20 400 20 0 0 0 0 0\n"
                                     "cpu1 40 0 30 400 30 0 0 0 0 0\n"
                                     "intr 12345\n";

        constexpr const char* NetDev =
            "Inter-|   Receive                                                |  Transmit\n"
            " face |bytes    packets errs drop fifo frame compressed multicast|bytes    packets errs drop fifo colls carrier compressed\n"
            "    lo:  858343    8856    0    0    0     0          0         0   858343    8856    0    0    0     0       0          0\n"
            "  eth0: 1000 10 2 1 0 0 0 0 2000 20 3 4 0 0 0 0\n"
            " wlan0: 300 3 0 0 0 0 0 0 400 4 0 0 0 0 0 0\n";

        constexpr const char* Snmp =
            "Ip: Forwarding DefaultTTL\n"
            "Ip: 1 64\n"
            "Tcp: RtoAlgorithm RtoMin RtoMax MaxConn ActiveOpens PassiveOpens AttemptFails EstabResets CurrEstab InSegs OutSegs RetransSegs\n"
            "Tcp: 1 200 120000 -1 1201 214 44 71 13 5000 4000 120\n";

        // Header, then: listening on 127.0.0.53:53 and 0.0.0.0:8123; established
        // 192.168.1.10:41000 → 93.184.216.34:443; connecting to 10.0.0.2:22;
        // a connection in to :8123; one to loopback; one in TIME_WAIT (06).
        constexpr const char* Tcp =
            "  sl  local_address rem_address   st tx_queue rx_queue tr tm->when retrnsmt   uid  timeout inode\n"
            "   0: 3500007F:0035 00000000:0000 0A 00000000:00000000 00:00000000 00000000   193        0 11146 1\n"
            "   1: 00000000:1FBB 00000000:0000 0A 00000000:00000000 00:00000000 00000000  1000        0 22222 1\n"
            "   2: 0A01A8C0:A028 22D8B85D:01BB 01 00000000:00000000 00:00000000 00000000  1000        0 33333 1\n"
            "   3: 0A01A8C0:A029 0200000A:0016 02 00000000:00000000 00:00000000 00000000  1000        0 44444 1\n"
            "   4: 0A01A8C0:1FBB 0300000A:C350 01 00000000:00000000 00:00000000 00000000  1000        0 55555 1\n"
            "   5: 0100007F:A02A 0100007F:1F90 01 00000000:00000000 00:00000000 00000000  1000        0 66666 1\n"
            "   6: 0A01A8C0:A02B 22D8B85D:01BB 06 00000000:00000000 00:00000000 00000000  1000        0 77777 1\n";

        constexpr const char* Mounts = "/dev/nvme0n1p8 / btrfs rw,relatime 0 0\n"
                                       "/dev/nvme0n1p8 /home btrfs rw,relatime 0 0\n"
                                       "proc /proc proc rw 0 0\n"
                                       "/dev/sda1 /media/My\\040Disk vfat rw 0 0\n";

        constexpr const char* Diskstats = " 259       0 nvme0n1 163568 14169 14481779 101739 430953 3738 16865050 1375712 0 88583\n"
                                          " 259       8 nvme0n1p8 100 0 500 0 200 0 700 0 0 0\n"
                                          "   7       0 loop0 1 2\n";
    }

    TEST(ParseMeminfo, ReadsBytes)
    {
        const MemInfo info = ParseMeminfo(Meminfo);
        EXPECT_DOUBLE_EQ(info.total, 16000000.0 * 1024);
        EXPECT_DOUBLE_EQ(info.available, 6000000.0 * 1024);
        EXPECT_DOUBLE_EQ(info.swapTotal, 8000000.0 * 1024);
        EXPECT_DOUBLE_EQ(info.swapFree, 7000000.0 * 1024);
    }

    TEST(ParsePressure, ReadsSomeAvg10)
    {
        EXPECT_DOUBLE_EQ(ParsePressure("some avg10=1.25 avg60=0.50 avg300=0.00 total=280\nfull avg10=9.00\n"), 1.25);
        EXPECT_DOUBLE_EQ(ParsePressure(""), 0);
    }

    TEST(ParseCpuStat, CountsIdleAndIowaitAsNotBusy)
    {
        const auto rows = ParseCpuStat(Stat);
        ASSERT_EQ(rows.size(), 3u);
        // total 1000, idle 800 + iowait 50
        EXPECT_EQ(rows[0], (std::pair<uint64_t, uint64_t>{150, 1000}));
        EXPECT_EQ(rows[1], (std::pair<uint64_t, uint64_t>{80, 500}));
    }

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

    TEST(ParseMounts, KeepsRealDisksAndUnescapesPaths)
    {
        const auto mounts = ParseMounts(Mounts);
        ASSERT_EQ(mounts.size(), 3u);
        EXPECT_EQ(mounts[0].device, "/dev/nvme0n1p8");
        EXPECT_EQ(mounts[1].path, "/home");
        EXPECT_EQ(mounts[2].path, "/media/My Disk");
    }

    TEST(ParseDiskstats, AddsSectorsReadAndWritten)
    {
        const auto sectors = ParseDiskstats(Diskstats);
        EXPECT_EQ(sectors.at("nvme0n1"), 14481779u + 16865050u);
        EXPECT_EQ(sectors.at("nvme0n1p8"), 1200u);
        EXPECT_EQ(sectors.count("loop0"), 0u);
    }

    TEST(Advance, ComputesLevelsFromTheLaterSample)
    {
        SystemSample before, after;
        after.time = 1'000'000;
        after.memTotal = 100;
        after.memAvailable = 30;
        after.swapTotal = 50;
        after.swapFree = 60;
        const SystemSnapshot s = Advance(before, after);
        EXPECT_DOUBLE_EQ(s.memUsed, 70);
        // More free than total never makes negative use.
        EXPECT_DOUBLE_EQ(s.swapUsed, 0);
    }

    TEST(Advance, ComputesRatesOverTheTimeBetween)
    {
        SystemSample before, after;
        before.time = 0;
        after.time = 2'000'000;
        before.rx = 1000;
        after.rx = 5000;
        before.tx = 100;
        after.tx = 50;
        before.activeOpens = 10;
        after.activeOpens = 13;
        before.cpu = {{100, 1000}, {50, 500}};
        after.cpu = {{350, 2000}, {50, 1000}};
        before.sectors["sda1"] = 10;
        after.sectors["sda1"] = 20;
        after.mounts = {{"/", "sda1", 1000, 400}, {"/media/usb", "sdb1", 10, 5}};
        const SystemSnapshot s = Advance(before, after);
        EXPECT_DOUBLE_EQ(s.rxRate, 2000);
        // Counters that went backwards (an interface reset) count as nothing.
        EXPECT_DOUBLE_EQ(s.txRate, 0);
        EXPECT_EQ(s.activeOpens, 3);
        EXPECT_FLOAT_EQ(s.cpu, 0.25f);
        ASSERT_EQ(s.cores.size(), 1u);
        EXPECT_FLOAT_EQ(s.cores[0], 0);
        ASSERT_EQ(s.disks.size(), 2u);
        EXPECT_DOUBLE_EQ(s.disks[0].ioRate, 10 * 512.0 / 2);
        // A disk without an earlier reading has no rate yet.
        EXPECT_DOUBLE_EQ(s.disks[1].ioRate, 0);
    }

    TEST(AppName, NamesTheAppInAUnit)
    {
        EXPECT_EQ(AppName("app-gnome-org.gnome.Software-3110.scope"), "Software");
        EXPECT_EQ(AppName("app-flatpak-org.mozilla.firefox-12.scope"), "firefox");
        EXPECT_EQ(AppName("app-gnome-firefox-4242.scope"), "firefox");
        EXPECT_EQ(AppName("app-org.gnome.Terminal.slice"), "Terminal");
        EXPECT_EQ(AppName("app-gnome\\x2dsession\\x2dmanager.slice"), "gnome-session-manager");
        EXPECT_EQ(AppName("app-gnome-org.gnome.Evolution\\x2dalarm\\x2dnotify-3101.scope"), "Evolution-alarm-notify");
        EXPECT_EQ(AppName("dbus-:1.2-org.gnome.Shell.CalendarServer@0.service"), "Shell.CalendarServer");
        EXPECT_EQ(AppName("org.gnome.Shell@wayland.service"), "Shell");
        EXPECT_EQ(AppName("pipewire.service"), "pipewire");
        // Only scopes end in a pid.
        EXPECT_EQ(AppName("localsearch-3.service"), "localsearch-3");
    }

    TEST(Advance, AddsUpAppsAndTheirCpu)
    {
        SystemSample before, after;
        before.time = 0;
        after.time = 2'000'000;
        before.units = {{"app-gnome-firefox-1.scope", 1'000'000, 0, 0}, {"app-gnome-firefox-2.scope", 0, 0, 0}};
        after.units = {{"app-gnome-firefox-1.scope", 2'000'000, 100, 3}, {"app-gnome-firefox-2.scope", 1'000'000, 50, 2},
            {"pipewire.service", 9'000'000, 10, 1}};
        const SystemSnapshot s = Advance(before, after);
        ASSERT_EQ(s.apps.size(), 2u);
        EXPECT_EQ(s.apps[0].name, "firefox");
        EXPECT_FLOAT_EQ(s.apps[0].cpu, 1);
        EXPECT_DOUBLE_EQ(s.apps[0].memory, 150);
        EXPECT_EQ(s.apps[0].processes, 5);
        // New since the last sample: no rate yet.
        EXPECT_EQ(s.apps[1].name, "pipewire");
        EXPECT_FLOAT_EQ(s.apps[1].cpu, 0);
    }

    TEST(Advance, ReadsTroubleSinceTheLastSample)
    {
        SystemSample before, after;
        after.time = 1'000'000;
        before.outSegs = 1000;
        after.outSegs = 2000;
        before.retransSegs = 10;
        after.retransSegs = 60;
        before.oomKills = 3;
        after.oomKills = 5;
        before.throttles = 7;
        after.throttles = 7;
        after.packageTemp = 81.5;
        after.cpuPressure = 12.5;
        after.exposed = {8123};
        after.links = {{"wg0", true, true}, {"eth0", false, false}};
        before.linkFaults["wg0"] = {1, 2};
        after.linkFaults["wg0"] = {4, 2};
        const SystemSnapshot s = Advance(before, after);
        EXPECT_FLOAT_EQ(s.retransmit, 0.05f);
        EXPECT_EQ(s.oomKills, 2);
        EXPECT_FALSE(s.throttling);
        EXPECT_DOUBLE_EQ(s.packageTemp, 81.5);
        EXPECT_DOUBLE_EQ(s.cpuPressure, 12.5);
        EXPECT_EQ(s.exposed, (std::vector<int>{8123}));
        ASSERT_EQ(s.links.size(), 2u);
        EXPECT_TRUE(s.links[0].vpn);
        EXPECT_EQ(s.links[0].errors, 3u);
        EXPECT_EQ(s.links[0].drops, 0u);
        // No counters from before: nothing to count.
        EXPECT_EQ(s.links[1].errors, 0u);
        after.throttles = 8;
        EXPECT_TRUE(Advance(before, after).throttling);
    }

    TEST(Advance, ContainersGetTheirCpu)
    {
        SystemSample before, after;
        after.time = 1'000'000;
        before.containers = {{"abc", "docker", "web", "nginx", 1'000'000, 0, 1}};
        after.containers = {{"abc", "docker", "web", "nginx", 1'500'000, 64e6, 3}, {"def", "podman", "db", "", 9'000'000, 1e6, 1}};
        const SystemSnapshot s = Advance(before, after);
        ASSERT_EQ(s.containers.size(), 2u);
        EXPECT_EQ(s.containers[0].name, "web");
        EXPECT_EQ(s.containers[0].image, "nginx");
        EXPECT_FLOAT_EQ(s.containers[0].cpu, 0.5f);
        EXPECT_DOUBLE_EQ(s.containers[0].memory, 64e6);
        EXPECT_EQ(s.containers[0].processes, 3);
        EXPECT_FLOAT_EQ(s.containers[1].cpu, 0);
    }

    TEST(FillTrend, TellsWhenAFillingDiskWillBeFull)
    {
        constexpr int64_t Minute = 60'000'000;
        FillTrend trend;
        trend.Add(0, 100);
        // Under 15 minutes of history: no guess yet.
        EXPECT_DOUBLE_EQ(trend.FullIn(10 * Minute, 110, 1000), 0);
        // Readings closer than 5 minutes apart are not kept.
        trend.Add(2 * Minute, 500);
        // 10 per minute over 20 minutes, with 800 left: 80 minutes.
        EXPECT_DOUBLE_EQ(trend.FullIn(20 * Minute, 300, 1100), 80 * 60);
        // Flat or shrinking: not filling.
        EXPECT_DOUBLE_EQ(trend.FullIn(30 * Minute, 100, 1000), 0);
        EXPECT_DOUBLE_EQ(trend.FullIn(30 * Minute, 90, 1000), 0);
        // A month away or more does not count.
        EXPECT_DOUBLE_EQ(trend.FullIn(60 * Minute, 101, 1e9), 0);
    }

    TEST(FillTrend, KeepsTheLastHour)
    {
        constexpr int64_t Minute = 60'000'000;
        FillTrend trend;
        for (int i = 0; i <= 24; ++i)
        {
            trend.Add(i * 5 * Minute, i < 12 ? 0 : 100);
        }
        // The flat first hour is forgotten: from 60 min (100) to 120 min (100).
        EXPECT_DOUBLE_EQ(trend.FullIn(120 * Minute, 100, 1000), 0);
        // From 60 min at 100 to 120 min at 160: 1 per minute, 840 to go.
        EXPECT_DOUBLE_EQ(trend.FullIn(120 * Minute, 160, 1000), 840 * 60);
    }

    TEST(ContainerScope, FindsDockerAndPodman)
    {
        EXPECT_EQ(ContainerScope("docker-0123abcd.scope"), (std::pair<std::string, std::string>{"docker", "0123abcd"}));
        EXPECT_EQ(ContainerScope("libpod-89ef.scope"), (std::pair<std::string, std::string>{"podman", "89ef"}));
        EXPECT_FALSE(ContainerScope("libpod-conmon-89ef.scope"));
        EXPECT_FALSE(ContainerScope("docker.service"));
        EXPECT_FALSE(ContainerScope("app-gnome-firefox-12.scope"));
    }

    TEST(DockerNames, ReadsIdNameAndImage)
    {
        const char* json = R"([{"Id":"aaa","Names":["/web"],"Image":"nginx:1.27","ImageID":"sha256:1","NetworkSettings":{"Networks":)"
                           R"({"bridge":{"NetworkID":"n1","EndpointID":"e1"}}}},{"Id":"bbb","Names":["/db"],"Image":"postgres"}])";
        const auto names = DockerNames(json);
        ASSERT_EQ(names.size(), 2u);
        EXPECT_EQ(names[0].id, "aaa");
        EXPECT_EQ(names[0].name, "web");
        EXPECT_EQ(names[0].image, "nginx:1.27");
        EXPECT_EQ(names[1].name, "db");
        EXPECT_TRUE(DockerNames("").empty());
    }

    TEST(PodmanNames, ReadsTheImageNameFromItsMetadata)
    {
        const char* json = R"([{"id":"ccc","names":["probe"],"image":"9f2e","metadata":"{\"image-name\":\"docker.io/library/alpine:latest\"}"},)"
                           R"({"id":"ddd","names":["bare"],"image":"77aa"}])";
        const auto names = PodmanNames(json);
        ASSERT_EQ(names.size(), 2u);
        EXPECT_EQ(names[0].name, "probe");
        EXPECT_EQ(names[0].image, "docker.io/library/alpine:latest");
        EXPECT_EQ(names[1].id, "ddd");
        EXPECT_EQ(names[1].image, "");
    }

    TEST(Sensors, KnowsThePackageSensorAndWhichLinksToShow)
    {
        EXPECT_TRUE(IsPackageLabel("Package id 0"));
        EXPECT_TRUE(IsPackageLabel("Tctl"));
        EXPECT_FALSE(IsPackageLabel("Core 8"));
        EXPECT_TRUE(ShowLink("wlp44s0f0"));
        EXPECT_TRUE(ShowLink("wg0"));
        EXPECT_TRUE(ShowLink("eth0"));
        for (const char* hidden : {"lo", "veth12ab", "docker0", "br-3f2a", "virbr0", ""})
        {
            EXPECT_FALSE(ShowLink(hidden)) << hidden;
        }
    }

    TEST(Advance, NeverDividesByATinyInterval)
    {
        SystemSample before, after;
        before.rx = 0;
        after.rx = 1000;
        // Same timestamp: treated as 50 ms.
        EXPECT_DOUBLE_EQ(Advance(before, after).rxRate, 1000 / 0.05);
    }
}
