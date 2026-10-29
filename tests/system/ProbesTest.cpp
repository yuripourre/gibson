#include "Sampler.h"
#include "probes/AppProbe.h"
#include "probes/ContainerProbe.h"
#include "probes/CpuProbe.h"
#include "probes/DiskProbe.h"
#include "probes/LinkProbe.h"
#include "probes/MemoryProbe.h"
#include "probes/NetworkProbe.h"
#include "probes/PressureProbe.h"
#include "probes/ThermalProbe.h"

#include "FakeFiles.h"
#include "ProcFixtures.h"

#include <gtest/gtest.h>

namespace Gibson
{
    using namespace ProcFixtures;
    using TestSupport::FakeFiles;

    namespace
    {
        constexpr const char* Manager = "/sys/fs/cgroup/user.slice/user-1000.slice/user@1000.service/";

        void AddCgroup(FakeFiles& files, const std::string& dir, int pids, uint64_t usec, uint64_t memory)
        {
            files.Add(dir + "pids.current", std::to_string(pids) + "\n");
            files.Add(dir + "cpu.stat", "usage_usec " + std::to_string(usec) + "\nuser_usec 1\n");
            files.Add(dir + "memory.current", std::to_string(memory) + "\n");
        }

        SystemSample ReadWith(Gibson::Probe&& probe)
        {
            SystemSample sample;
            probe.Read(sample);
            return sample;
        }
    }

    TEST(MemoryProbe, ReadsMemoryAndKills)
    {
        FakeFiles files;
        files.Add("/proc/meminfo", Meminfo);
        files.Add("/proc/vmstat", "pgfault 9\noom_kill 3\n");
        const SystemSample sample = ReadWith(MemoryProbe{files});
        EXPECT_DOUBLE_EQ(sample.memTotal, 16000000.0 * 1024);
        EXPECT_DOUBLE_EQ(sample.swapFree, 7000000.0 * 1024);
        EXPECT_EQ(sample.oomKills, 3u);
    }

    TEST(PressureProbe, ReadsAllThreeStalls)
    {
        FakeFiles files;
        files.Add("/proc/pressure/memory", "some avg10=1.50 avg60=0 avg300=0 total=1\n");
        files.Add("/proc/pressure/cpu", "some avg10=12.00 avg60=0 avg300=0 total=1\n");
        files.Add("/proc/pressure/io", "some avg10=3.25 avg60=0 avg300=0 total=1\n");
        const SystemSample sample = ReadWith(PressureProbe{files});
        EXPECT_DOUBLE_EQ(sample.memPressure, 1.5);
        EXPECT_DOUBLE_EQ(sample.cpuPressure, 12);
        EXPECT_DOUBLE_EQ(sample.ioPressure, 3.25);
    }

    TEST(CpuProbe, ReadsEveryCore)
    {
        FakeFiles files;
        files.Add("/proc/stat", Stat);
        EXPECT_EQ(ReadWith(CpuProbe{files}).cpu.size(), 3u);
    }

    TEST(ThermalProbe, FindsThePackageSensorOnce)
    {
        FakeFiles files;
        files.Add("/sys/class/hwmon/hwmon2/name", "nvme\n");
        files.Add("/sys/class/hwmon/hwmon2/temp1_label", "Composite\n");
        files.Add("/sys/class/hwmon/hwmon8/temp1_label", "Package id 0\n");
        files.Add("/sys/class/hwmon/hwmon8/temp1_input", "78000\n");
        files.Add("/sys/class/hwmon/hwmon8/temp2_label", "Core 0\n");
        files.Add("/sys/devices/system/cpu/cpu0/thermal_throttle/package_throttle_count", "42\n");
        ThermalProbe probe{files};
        SystemSample sample;
        probe.Read(sample);
        EXPECT_DOUBLE_EQ(sample.packageTemp, 78);
        EXPECT_EQ(sample.throttles, 42u);
        // Later reads use the sensor found the first time.
        files.Add("/sys/class/hwmon/hwmon8/temp1_input", "81500\n");
        probe.Read(sample);
        EXPECT_DOUBLE_EQ(sample.packageTemp, 81.5);
    }

    TEST(ThermalProbe, NoSensorMeansNoTemperature)
    {
        FakeFiles files;
        EXPECT_DOUBLE_EQ(ReadWith(ThermalProbe{files}).packageTemp, 0);
        EXPECT_TRUE(IsPackageLabel("Tctl"));
        EXPECT_FALSE(IsPackageLabel("Core 8"));
    }

    TEST(NetworkProbe, ReadsTrafficCountersAndSockets)
    {
        FakeFiles files;
        files.Add("/proc/net/dev", NetDev);
        files.Add("/proc/net/snmp", Snmp);
        files.Add("/proc/net/tcp", Tcp);
        const SystemSample sample = ReadWith(NetworkProbe{files});
        EXPECT_EQ(sample.rx, 1300u);
        EXPECT_EQ(sample.tx, 2400u);
        EXPECT_EQ(sample.linkFaults.at("eth0"), (std::pair<uint64_t, uint64_t>{5, 5}));
        EXPECT_EQ(sample.retransSegs, 120u);
        EXPECT_EQ(sample.listening, (std::vector<int>{53, 8123}));
        EXPECT_EQ(sample.exposed, (std::vector<int>{8123}));
        EXPECT_EQ(sample.sockets.size(), 3u);
    }

    TEST(LinkProbe, ShowsRealInterfacesAndSpotsVpns)
    {
        FakeFiles files;
        files.Add("/sys/class/net/wlan0/operstate", "up\n");
        files.Add("/sys/class/net/wlan0/type", "1\n");
        files.Add("/sys/class/net/eth0/operstate", "down\n");
        files.Add("/sys/class/net/wg0/operstate", "unknown\n");
        files.Add("/sys/class/net/wg0/uevent", "DEVTYPE=wireguard\nINTERFACE=wg0\n");
        files.Add("/sys/class/net/tun0/operstate", "unknown\n");
        files.Add("/sys/class/net/tun0/type", "65534\n");
        files.Add("/sys/class/net/lo/operstate", "unknown\n");
        files.Add("/sys/class/net/docker0/operstate", "up\n");
        files.Add("/sys/class/net/veth9f/operstate", "up\n");
        const auto links = ReadWith(LinkProbe{files}).links;
        ASSERT_EQ(links.size(), 4u);
        EXPECT_EQ(links[0].name, "eth0");
        EXPECT_FALSE(links[0].up);
        EXPECT_EQ(links[1].name, "tun0");
        EXPECT_TRUE(links[1].vpn);
        EXPECT_EQ(links[2].name, "wg0");
        EXPECT_TRUE(links[2].up);
        EXPECT_TRUE(links[2].vpn);
        EXPECT_EQ(links[3].name, "wlan0");
        EXPECT_FALSE(links[3].vpn);
        EXPECT_FALSE(ShowLink("br-3f2a"));
    }

    TEST(DiskProbe, ReadsEachDiskOnceWithItsDevice)
    {
        FakeFiles files;
        files.Add("/proc/self/mounts", Mounts);
        files.Add("/proc/diskstats", Diskstats);
        files.AddSpace("/", {1000, 400});
        files.AddSpace("/media/My Disk", {50, 5});
        files.AddLink("/dev/sda1", "/dev/sda1");
        const SystemSample sample = ReadWith(DiskProbe{files});
        // /home shares / 's device, so it is not counted twice.
        ASSERT_EQ(sample.mounts.size(), 2u);
        EXPECT_EQ(sample.mounts[0].path, "/");
        EXPECT_EQ(sample.mounts[0].device, "nvme0n1p8");
        EXPECT_DOUBLE_EQ(sample.mounts[0].used, 400);
        EXPECT_EQ(sample.mounts[1].device, "sda1");
        EXPECT_EQ(sample.sectors.at("nvme0n1p8"), 1200u);
    }

    TEST(DiskProbe, ADiskWithoutSpaceIsSkipped)
    {
        FakeFiles files;
        files.Add("/proc/self/mounts", Mounts);
        EXPECT_TRUE(ReadWith(DiskProbe{files}).mounts.empty());
    }

    TEST(AppProbe, ReadsLiveUnitsButNotCommands)
    {
        FakeFiles files;
        const std::string apps = std::string(Manager) + "app.slice/";
        AddCgroup(files, apps + "app-gnome-firefox-12.scope/", 30, 5000, 900);
        AddCgroup(files, apps + "app-gnome-gone-13.scope/", 0, 1, 1);
        AddCgroup(files, apps + "gibson-cmd-1-2.scope/", 2, 1, 1);
        AddCgroup(files, std::string(Manager) + "session.slice/pipewire.service/", 3, 70, 10);
        files.Add(apps + "cgroup.procs", "");
        const auto units = ReadWith(AppProbe{files, Manager}).units;
        ASSERT_EQ(units.size(), 2u);
        EXPECT_EQ(units[0].name, "app-gnome-firefox-12.scope");
        EXPECT_EQ(units[0].cpuUsec, 5000u);
        EXPECT_DOUBLE_EQ(units[0].memory, 900);
        EXPECT_EQ(units[0].processes, 30);
        EXPECT_EQ(units[1].name, "pipewire.service");
    }

    TEST(ContainerProbe, NamesContainersByAskingOnlyOnce)
    {
        FakeFiles files;
        AddCgroup(files, "/sys/fs/cgroup/system.slice/docker-aaaa1111bbbb2222.scope/", 3, 100, 64);
        AddCgroup(files, "/sys/fs/cgroup/system.slice/docker-cccc3333dddd4444.scope/", 1, 1, 1);
        AddCgroup(files, "/sys/fs/cgroup/system.slice/libpod-conmon-xyz.scope/", 1, 1, 1);
        int asked = 0;
        ContainerProbe probe{files, Manager, [&] {
            ++asked;
            return std::string(R"([{"Id":"aaaa1111bbbb2222","Names":["/web"],"Image":"nginx"}])");
        }};
        SystemSample sample;
        probe.Read(sample);
        ASSERT_EQ(sample.containers.size(), 2u);
        EXPECT_EQ(sample.containers[0].name, "web");
        EXPECT_EQ(sample.containers[0].image, "nginx");
        EXPECT_EQ(sample.containers[0].engine, "docker");
        EXPECT_EQ(sample.containers[0].processes, 3);
        // Docker did not know the second: it keeps its short id.
        EXPECT_EQ(sample.containers[1].name, "cccc3333dddd");
        sample = {};
        probe.Read(sample);
        EXPECT_EQ(asked, 1);
        EXPECT_EQ(sample.containers[0].name, "web");
    }

    TEST(Sampler, RunsEveryProbeOnOneSample)
    {
        FakeFiles files;
        files.Add("/proc/meminfo", Meminfo);
        files.Add("/proc/stat", Stat);
        std::vector<std::unique_ptr<Gibson::Probe>> probes;
        probes.push_back(std::make_unique<MemoryProbe>(files));
        probes.push_back(std::make_unique<CpuProbe>(files));
        Sampler sampler{std::move(probes)};
        const SystemSample sample = sampler.Read(1234);
        EXPECT_EQ(sample.time, 1234);
        EXPECT_GT(sample.memTotal, 0);
        EXPECT_EQ(sample.cpu.size(), 3u);
    }

    TEST(Sampler, FindsTheUsersManager)
    {
        FakeFiles files;
        files.Add("/proc/self/cgroup", "0::/user.slice/user-1000.slice/user@1000.service/app.slice/vte-spawn-1.scope\n");
        EXPECT_EQ(UserManagerCgroup(files), "/sys/fs/cgroup/user.slice/user-1000.slice/user@1000.service/");
    }
}
