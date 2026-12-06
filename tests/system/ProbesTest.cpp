#include "Sampler.h"
#include "probes/AppProbe.h"
#include "probes/ContainerProbe.h"
#include "probes/CpuProbe.h"
#include "probes/DiskProbe.h"
#include "probes/LinkProbe.h"
#include "probes/MemoryProbe.h"
#include "probes/NetworkProbe.h"
#include "probes/PressureProbe.h"
#include "probes/SocketOwnerProbe.h"
#include "probes/ThermalProbe.h"
#include "probes/VideoProbe.h"

#include "FakeFiles.h"
#include "ProcFixtures.h"

#include <gtest/gtest.h>

#include <tuple>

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

        // NVML as a driver would answer it, or not at all.
        class FakeNvidia : public NvidiaMemory
        {
        public:
            explicit FakeNvidia(std::optional<GpuMemory> card, std::string* asked = nullptr)
                : m_card{std::move(card)}
                , m_asked{asked}
            {
            }
            std::optional<GpuMemory> Card(const std::string& pciBusId) override
            {
                if (m_asked != nullptr)
                {
                    *m_asked = pciBusId;
                }
                return m_card;
            }
            std::optional<GpuMemory> Largest() override
            {
                return m_card;
            }

        private:
            std::optional<GpuMemory> m_card;
            std::string* m_asked;
        };

        void AddNvidiaCard(FakeFiles& files)
        {
            files.AddLink("/sys/class/drm/card1/device", "/sys/devices/pci/0000:01:00.0");
            files.Add("/sys/devices/pci/0000:01:00.0", "");
            files.AddLink("/sys/devices/pci/0000:01:00.0/driver", "nvidia");
            // A 256 MiB BAR (no Resizable BAR) and the desktop's 64 MiB in fdinfo.
            files.Add("/sys/devices/pci/0000:01:00.0/resource", "0x00000000e0000000 0x00000000efffffff 0x0000000000042208\n");
            files.Add("/proc/7/fdinfo/3", "drm-pdev:\t0000:01:00.0\ndrm-client-id:\t1\ndrm-memory-vram:\t65536 KiB\n");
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

    TEST(VideoProbe, ReadsMemInfoOnDedicatedCards)
    {
        FakeFiles files;
        files.AddLink("/sys/class/drm/card0/device", "/sys/devices/pci/0000:01:00.0");
        files.Add("/sys/devices/pci/0000:01:00.0", "");
        files.Add("/sys/devices/pci/0000:01:00.0/mem_info_vram_total", "8589934592\n");
        files.Add("/sys/devices/pci/0000:01:00.0/mem_info_vram_used", "1073741824\n");
        files.AddLink("/sys/devices/pci/0000:01:00.0/driver", "amdgpu");
        const SystemSample sample = ReadWith(VideoProbe{files});
        ASSERT_EQ(sample.gpus.size(), 1u);
        EXPECT_DOUBLE_EQ(sample.gpus[0].total, 8589934592);
        EXPECT_DOUBLE_EQ(sample.gpus[0].used, 1073741824);
        EXPECT_EQ(sample.gpus[0].name, "amdgpu");
    }

    TEST(VideoProbe, AsksNvmlForNvidiaCardsSoCudaCounts)
    {
        FakeFiles files;
        AddNvidiaCard(files);
        std::string asked;
        const GpuMemory card{.total = 25769803776.0, .used = 20401094656.0, .name = "NVIDIA GeForce RTX 3090"};
        const SystemSample sample = ReadWith(VideoProbe{files, std::make_unique<FakeNvidia>(card, &asked)});
        EXPECT_EQ(asked, "0000:01:00.0");
        ASSERT_EQ(sample.gpus.size(), 1u);
        EXPECT_DOUBLE_EQ(sample.gpus[0].total, card.total);
        EXPECT_DOUBLE_EQ(sample.gpus[0].used, card.used);
        EXPECT_EQ(sample.gpus[0].name, card.name);
    }

    TEST(VideoProbe, WithoutNvmlFallsBackToTheBarAndFdinfo)
    {
        FakeFiles files;
        AddNvidiaCard(files);
        const SystemSample sample = ReadWith(VideoProbe{files, std::make_unique<FakeNvidia>(std::nullopt)});
        ASSERT_EQ(sample.gpus.size(), 1u);
        EXPECT_DOUBLE_EQ(sample.gpus[0].total, 256.0 * 1024 * 1024);
        EXPECT_DOUBLE_EQ(sample.gpus[0].used, 64.0 * 1024 * 1024);
        EXPECT_EQ(sample.gpus[0].name, "NVIDIA");
    }

    TEST(VideoProbe, AmdCardsNeverAskNvml)
    {
        FakeFiles files;
        files.AddLink("/sys/class/drm/card0/device", "/sys/devices/pci/0000:03:00.0");
        files.Add("/sys/devices/pci/0000:03:00.0", "");
        files.Add("/sys/devices/pci/0000:03:00.0/mem_info_vram_total", "100\n");
        files.Add("/sys/devices/pci/0000:03:00.0/mem_info_vram_used", "40\n");
        files.AddLink("/sys/devices/pci/0000:03:00.0/driver", "amdgpu");
        std::string asked = "none";
        const SystemSample sample = ReadWith(VideoProbe{files, std::make_unique<FakeNvidia>(GpuMemory{1, 0, "NVIDIA"}, &asked)});
        EXPECT_EQ(asked, "none");
        ASSERT_EQ(sample.gpus.size(), 1u);
        EXPECT_DOUBLE_EQ(sample.gpus[0].used, 40);
    }

    TEST(VideoProbe, ReadsTheCardNamedFromPciIdsAndLeavesOutTheProcessorsIntegratedGraphics)
    {
        // Hunyuan: a Radeon AI PRO R9700 and the Ryzen's integrated GPU, the small one listed first.
        FakeFiles files;
        files.AddLink("/sys/class/drm/card1/device", "/sys/devices/pci/0000:7c:00.0");
        files.AddLink("/sys/class/drm/card2/device", "/sys/devices/pci/0000:03:00.0");
        // A connector of the same card is no card of its own.
        files.AddLink("/sys/class/drm/card2-DP-4/device", "/sys/devices/pci/0000:03:00.0");
        for (const auto& [pdev, total, used, id] :
            {std::tuple{"0000:7c:00.0", "2147483648", "310947840", "0x13c0"}, std::tuple{"0000:03:00.0", "32061259776", "59912192", "0x7551"}})
        {
            const std::string device = std::string("/sys/devices/pci/") + pdev;
            files.Add(device, "");
            files.Add(device + "/mem_info_vram_total", std::string(total) + "\n");
            files.Add(device + "/mem_info_vram_used", std::string(used) + "\n");
            files.Add(device + "/vendor", "0x1002\n");
            files.Add(device + "/device", std::string(id) + "\n");
            files.AddLink(device + "/driver", "amdgpu");
            // Only a card with memory of its own says who made it.
            if (std::string(total) != "2147483648")
            {
                files.Add(device + "/mem_info_vram_vendor", "samsung\n");
            }
        }
        files.Add("/usr/share/hwdata/pci.ids",
            "# comment\n10de  NVIDIA Corporation\n\t13c0  GM204 [GeForce GTX 980]\n"
            "1002  Advanced Micro Devices, Inc. [AMD/ATI]\n\t13c0  Granite Ridge [Radeon 610M]\n\t7551  Navi 48 [Radeon AI PRO R9700]\n");
        const SystemSample sample = ReadWith(VideoProbe{files});
        // The Ryzen's integrated graphics has no memory vendor: it is not counted beside a card of its own.
        ASSERT_EQ(sample.gpus.size(), 1u);
        EXPECT_EQ(sample.gpus[0], (VideoMemory{"Radeon AI PRO R9700", 59912192, 32061259776}));
    }

    TEST(VideoProbe, AnIntegratedGpuAloneIsTheComputersGraphics)
    {
        FakeFiles files;
        files.AddLink("/sys/class/drm/card0/device", "/sys/devices/pci/0000:10:00.0");
        files.Add("/sys/devices/pci/0000:10:00.0", "");
        files.Add("/sys/devices/pci/0000:10:00.0/mem_info_vram_total", "2147483648\n");
        files.Add("/sys/devices/pci/0000:10:00.0/mem_info_vram_used", "1000\n");
        files.AddLink("/sys/devices/pci/0000:10:00.0/driver", "amdgpu");
        EXPECT_EQ(ReadWith(VideoProbe{files}).gpus.size(), 1u);
    }

    TEST(VideoProbe, AnIntelIntegratedGpuIsSharedMemoryAfterTheCardWithVram)
    {
        // This laptop: an RTX 4090 Laptop GPU and Meteor Lake's Arc Graphics, which has no VRAM.
        FakeFiles files;
        AddNvidiaCard(files);
        files.AddLink("/sys/class/drm/card0/device", "/sys/devices/pci/0000:00:02.0");
        files.Add("/sys/devices/pci/0000:00:02.0", "");
        files.AddLink("/sys/devices/pci/0000:00:02.0/driver", "i915");
        files.Add("/sys/devices/pci/0000:00:02.0/vendor", "0x8086\n");
        files.Add("/sys/devices/pci/0000:00:02.0/device", "0x7d55\n");
        files.Add("/usr/share/hwdata/pci.ids", "8086  Intel Corporation\n\t7d55  Meteor Lake-P [Intel Arc Graphics]\n");
        files.Add("/proc/meminfo", "MemTotal:       65536000 kB\nMemFree: 1 kB\n");
        // Two programs; one has two fds of one client. Units as i915 writes them, and a plain byte count.
        files.Add("/proc/8/fdinfo/4", "drm-driver:\ti915\ndrm-pdev:\t0000:00:02.0\ndrm-client-id:\t5\n"
                                     "drm-total-system0:\t500 MiB\ndrm-resident-system0:\t300 MiB\ndrm-resident-stolen-local0:\t0\n");
        files.Add("/proc/8/fdinfo/5", "drm-driver:\ti915\ndrm-pdev:\t0000:00:02.0\ndrm-client-id:\t5\ndrm-resident-system0:\t300 MiB\n");
        files.Add("/proc/9/fdinfo/3", "drm-driver:\ti915\ndrm-pdev:\t0000:00:02.0\ndrm-client-id:\t6\ndrm-resident-system0:\t26214400\n");
        const GpuMemory rtx{.total = 17171480576.0, .used = 1e9, .name = "NVIDIA GeForce RTX 4090 Laptop GPU"};
        const SystemSample sample = ReadWith(VideoProbe{files, std::make_unique<FakeNvidia>(rtx)});
        ASSERT_EQ(sample.gpus.size(), 2u);
        // The card with VRAM first, though half the RAM (32 GB) is more than its 16 GB.
        EXPECT_EQ(sample.gpus[0].name, rtx.name);
        EXPECT_FALSE(sample.gpus[0].shared);
        const VideoMemory& arc = sample.gpus[1];
        EXPECT_TRUE(arc.shared);
        EXPECT_EQ(arc.name, "Intel Arc Graphics");
        EXPECT_DOUBLE_EQ(arc.total, 65536000.0 * 1024 / 2);
        EXPECT_DOUBLE_EQ(arc.used, 325.0 * 1024 * 1024);
    }

    TEST(VideoParsers, APciDeviceIsNamedUnderItsOwnVendor)
    {
        const std::string ids = "10de  NVIDIA Corporation\n\t13c0  GM204 [GeForce GTX 980]\n\t\t1043 8504  subsystem\n"
                                "1002  Advanced Micro Devices, Inc. [AMD/ATI]\n\t13c0  Granite Ridge [Radeon 610M]\n\t1304  Kaveri\n"
                                "1003  Other\n\t7551  Not this one\n";
        EXPECT_EQ(PciDeviceName(ids, "0x1002\n", "0x13c0\n"), "Radeon 610M");
        EXPECT_EQ(PciDeviceName(ids, "0x10de", "0x13C0"), "GeForce GTX 980");
        EXPECT_EQ(PciDeviceName(ids, "0x1002", "0x1304"), "Kaveri");
        EXPECT_EQ(PciDeviceName(ids, "0x1002", "0x7551"), "");
        EXPECT_EQ(PciDeviceName(ids, "bad", "0x7551"), "");
        EXPECT_EQ(PciDeviceName("", "0x1002", "0x13c0"), "");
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
        EXPECT_EQ(sample.listeners.size(), 2u);
    }

    TEST(SocketOwnerProbe, NamesTheProcessAndParentApp)
    {
        FakeFiles files;
        const std::string scope = std::string(Manager) + "app.slice/app-claude-1.scope/";
        AddCgroup(files, scope, 1, 1, 1);
        files.Add(scope + "cgroup.procs", "42\n");
        files.Add("/proc/42/comm", "claude\n");
        files.Add("/proc/42/cgroup", "0::/user.slice/user-1000.slice/user@1000.service/app.slice/app-claude-1.scope\n");
        files.AddLink("/proc/42/fd/3", "socket:[100]");
        SystemSample sample;
        sample.sockets.push_back({.remote = "93.184.216.34", .remotePort = 443, .localPort = 40000, .established = true, .outgoing = true, .inode = 100, .process = {}, .app = {}});
        SocketOwnerProbe probe{files, Manager};
        probe.Read(sample);
        ASSERT_EQ(sample.sockets.size(), 1u);
        EXPECT_EQ(sample.sockets[0].process, "claude");
        EXPECT_EQ(sample.sockets[0].app, "app-claude-1.scope");
        files.AddLink("/proc/42/fd/3", "pipe:[1]");
        probe.Read(sample);
        EXPECT_EQ(sample.sockets[0].process, "claude");
    }

    TEST(SocketOwnerProbe, ATerminalSessionCountsAsTheTerminalSlice)
    {
        FakeFiles files;
        const std::string slice = std::string(Manager) + "session.slice/app-org.gnome.Terminal.slice/";
        AddCgroup(files, slice, 1, 1, 1);
        const std::string scope = slice + "vte-spawn-1.scope/";
        files.Add(scope + "cgroup.procs", "20\n");
        files.Add("/proc/20/comm", "claude\n");
        files.Add("/proc/20/cgroup",
            "0::/user.slice/user-1000.slice/user@1000.service/session.slice/app-org.gnome.Terminal.slice/vte-spawn-1.scope\n");
        files.AddLink("/proc/20/fd/4", "socket:[200]");
        SystemSample sample;
        sample.sockets.push_back({.remote = "1.2.3.4", .remotePort = 443, .localPort = 40001, .established = true, .outgoing = true, .inode = 200, .process = {}, .app = {}});
        SocketOwnerProbe probe{files, Manager};
        probe.Read(sample);
        EXPECT_EQ(sample.sockets[0].app, "app-org.gnome.Terminal.slice");
    }

    TEST(SocketOwnerProbe, NamesWhoListensOnEachPort)
    {
        FakeFiles files;
        // A dev server in the session, a user service outside it, and a
        // resolver run by another user, whose files cannot be read.
        const std::string scope = std::string(Manager) + "app.slice/app-ptyxis-1.scope/";
        AddCgroup(files, scope, 1, 1, 1);
        files.Add(scope + "cgroup.procs", "42\n");
        files.Add("/proc/42/comm", "python3\n");
        files.AddLink("/proc/42/fd/5", "socket:[300]");
        files.AddLink("/proc/42/fd/6", "socket:[301]");
        files.Add("/proc/77/comm", "ollama\n");
        files.AddLink("/proc/77/fd/3", "socket:[400]");
        files.Add("/proc/500/comm", "systemd-resolve\n");
        files.Add("/etc/passwd", "root:x:0:0::/root:/bin/bash\nsystemd-resolve:x:193:193::/:/sbin/nologin\n");
        SystemSample sample;
        // 8000 over IPv4 and IPv6; 9000's user has no name.
        sample.listeners = {{8000, 300, 1000}, {8000, 301, 1000}, {11434, 400, 1000}, {53, 500, 193}, {9000, 600, 4242}};
        SocketOwnerProbe probe{files, Manager};
        probe.Read(sample);
        EXPECT_EQ(sample.listenerOwners.at(8000).process, "python3");
        EXPECT_EQ(sample.listenerOwners.at(11434).process, "ollama");
        EXPECT_TRUE(sample.listenerOwners.at(53).process.empty());
        EXPECT_EQ(sample.listenerOwners.at(53).user, "systemd-resolve");
        EXPECT_EQ(sample.listenerOwners.at(9000).user, "uid 4242");

        // Found once: the processes leaving their fds behind changes nothing.
        files.AddLink("/proc/42/fd/5", "pipe:[1]");
        files.AddLink("/proc/77/fd/3", "pipe:[2]");
        probe.Read(sample);
        EXPECT_EQ(sample.listenerOwners.at(8000).process, "python3");
        EXPECT_EQ(sample.listenerOwners.at(11434).process, "ollama");

        // A port nobody listens on any more is forgotten.
        sample.listeners = {{8000, 300, 1000}};
        probe.Read(sample);
        EXPECT_EQ(sample.listenerOwners.size(), 1u);
    }

    TEST(SocketOwnerProbe, AProcessBeatsAUserOnTheSamePort)
    {
        FakeFiles files;
        files.Add("/proc/9/comm", "sshd\n");
        files.AddLink("/proc/9/fd/3", "socket:[701]");
        SystemSample sample;
        // The IPv4 socket's process cannot be found, the IPv6 one's can.
        sample.listeners = {{22, 700, 0}, {22, 701, 0}};
        SocketOwnerProbe probe{files, Manager};
        probe.Read(sample);
        EXPECT_EQ(sample.listenerOwners.at(22).process, "sshd");
    }

    TEST(SocketOwnerProbe, RemembersTheCommandOfWhoListens)
    {
        FakeFiles files;
        files.Add("/proc/42/comm", "python3\n");
        files.AddLink("/proc/42/exe", "/home/x/ComfyUI/venv/bin/python");
        files.AddLink("/proc/42/cwd", "/home/x/ComfyUI");
        files.Add("/proc/42/cmdline", std::string("python\0main.py", sizeof("python\0main.py") - 1));
        files.AddLink("/proc/42/fd/5", "socket:[300]");
        SystemSample sample;
        sample.listeners = {{8188, 300, 1000}};
        SocketOwnerProbe probe{files, Manager};
        probe.Read(sample);
        ASSERT_TRUE(sample.listenerOwners.contains(8188));
        EXPECT_EQ(sample.listenerOwners.at(8188).process, "python3");
        EXPECT_NE(sample.listenerOwners.at(8188).command.find("ComfyUI"), std::string::npos);
        EXPECT_NE(sample.listenerOwners.at(8188).command.find("main.py"), std::string::npos);
    }

    TEST(LinkProbe, ShowsRealInterfacesAndSpotsVpns)
    {
        FakeFiles files;
        files.Add("/sys/class/net/wlan0/operstate", "up\n");
        files.Add("/sys/class/net/wlan0/type", "1\n");
        files.Add("/sys/class/net/wlan0/uevent", "DEVTYPE=wlan\nINTERFACE=wlan0\n");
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
        // A Wi-Fi card says so; the wired and the VPNs are not.
        EXPECT_EQ(links[3].name, "wlan0");
        EXPECT_TRUE(links[3].wireless);
        EXPECT_FALSE(links[0].wireless);
        EXPECT_FALSE(links[2].wireless);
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
        EXPECT_TRUE(units[0].foreground.empty());
        EXPECT_TRUE(units[0].iconFile.empty());
    }

    TEST(AppProbe, ReadsTheForegroundCommandOfATerminal)
    {
        FakeFiles files;
        const std::string slice = std::string(Manager) + "app.slice/app-org.gnome.Terminal.slice/";
        AddCgroup(files, slice, 2, 100, 1000);
        const std::string scope = slice + "vte-spawn-1.scope/";
        files.Add(scope + "cgroup.procs", "10\n20\n");
        files.Add("/proc/10/comm", "bash\n");
        files.Add("/proc/10/stat", "10 (bash) S 1 10 10 0 20\n");
        files.Add("/proc/20/comm", "claude\n");
        files.Add("/proc/20/stat", "20 (claude) S 10 20 10 0 20\n");
        const auto units = ReadWith(AppProbe{files, Manager}).units;
        ASSERT_EQ(units.size(), 1u);
        EXPECT_EQ(units[0].foreground, "claude");
    }

    TEST(AppProbe, AResumedClaudeAgreesWithTheOthers)
    {
        FakeFiles files;
        const std::string slice = std::string(Manager) + "app.slice/app-org.gnome.Terminal.slice/";
        AddCgroup(files, slice, 2, 100, 1000);
        files.Add(slice + "vte-spawn-1.scope/cgroup.procs", "20\n");
        files.Add("/proc/20/comm", "claude\n");
        files.Add("/proc/20/stat", "20 (claude) S 1 20 20 0 20\n");
        // `claude --resume` runs as its version.
        files.Add(slice + "vte-spawn-2.scope/cgroup.procs", "30\n");
        files.Add("/proc/30/comm", "2.1.328\n");
        files.Add("/proc/30/stat", "30 (2.1.328) S 1 30 30 0 30\n");
        files.AddLink("/proc/30/exe", "/home/me/.local/share/claude/versions/2.1.328");
        const auto units = ReadWith(AppProbe{files, Manager}).units;
        ASSERT_EQ(units.size(), 1u);
        EXPECT_EQ(units[0].foreground, "claude");
    }

    TEST(AppProbe, ReadsTheClaudeSessionsOfATerminal)
    {
        FakeFiles files;
        const std::string sessions = "/home/me/.claude/sessions/";
        const std::string slice = std::string(Manager) + "app.slice/app-org.gnome.Terminal.slice/";
        AddCgroup(files, slice, 3, 100, 1000);
        files.Add(slice + "vte-spawn-1.scope/cgroup.procs", "10\n20\n");
        files.Add("/proc/10/comm", "bash\n");
        files.Add("/proc/10/stat", "10 (bash) S 1 10 10 0 20 0 0 0 0 0 0 0 0 0 20 0 1 0 500 0\n");
        // A shell's pid with a file of its own is not a session.
        files.Add(sessions + "10.json", R"({"pid":10,"procStart":"500","status":"busy"})");
        files.Add("/proc/20/comm", "claude\n");
        files.Add("/proc/20/stat", "20 (claude) S 10 20 10 0 20 0 0 0 0 0 0 0 0 0 20 0 1 0 777 0\n");
        files.Add(sessions + "20.json",
            R"({"pid":20,"sessionId":"a-b","cwd":"/home/me/src","procStart":"777","peerFeatures":["notify_idle"],"name":"src-1a","status":"waiting","statusUpdatedAt":1795121917376})");
        // A claude whose file is from an earlier process with its pid.
        files.Add(slice + "vte-spawn-2.scope/cgroup.procs", "30\n");
        files.Add("/proc/30/comm", "claude\n");
        files.Add("/proc/30/stat", "30 (claude) S 1 30 30 0 30 0 0 0 0 0 0 0 0 0 20 0 1 0 900 0\n");
        files.Add(sessions + "30.json", R"({"pid":30,"procStart":"123","status":"busy"})");
        const auto units = ReadWith(AppProbe{files, Manager, sessions}).units;
        ASSERT_EQ(units.size(), 1u);
        EXPECT_EQ(units[0].foreground, "claude");
        ASSERT_EQ(units[0].claude.size(), 1u);
        EXPECT_EQ(units[0].claude[0], (ClaudeSession{"20", "waiting", 1795121917376, "/home/me/src", "src-1a"}));
    }

    TEST(AppProbe, ReadsNoClaudeSessionsWithoutTheirFolder)
    {
        FakeFiles files;
        const std::string slice = std::string(Manager) + "app.slice/app-org.gnome.Terminal.slice/";
        AddCgroup(files, slice, 1, 100, 1000);
        files.Add(slice + "vte-spawn-1.scope/cgroup.procs", "20\n");
        files.Add("/proc/20/comm", "claude\n");
        files.Add("/proc/20/stat", "20 (claude) S 1 20 20 0 20 0 0 0 0 0 0 0 0 0 20 0 1 0 777 0\n");
        files.Add("20.json", R"({"pid":20,"procStart":"777","status":"busy"})");
        EXPECT_TRUE(ReadWith(AppProbe{files, Manager}).units.at(0).claude.empty());
    }

    TEST(AppProbe, DropsTheForegroundCommandWhenSessionsDisagree)
    {
        FakeFiles files;
        const std::string slice = std::string(Manager) + "app.slice/app-org.gnome.Terminal.slice/";
        AddCgroup(files, slice, 2, 100, 1000);
        files.Add(slice + "vte-spawn-1.scope/cgroup.procs", "20\n");
        files.Add("/proc/20/comm", "claude\n");
        files.Add("/proc/20/stat", "20 (claude) S 1 20 20 0 20\n");
        files.Add(slice + "vte-spawn-2.scope/cgroup.procs", "30\n");
        files.Add("/proc/30/comm", "vim\n");
        files.Add("/proc/30/stat", "30 (vim) S 1 30 30 0 30\n");
        const auto units = ReadWith(AppProbe{files, Manager}).units;
        ASSERT_EQ(units.size(), 1u);
        EXPECT_TRUE(units[0].foreground.empty());
    }

    TEST(AppProbe, APlainShellWindowKeepsTheTerminalsOwnIcon)
    {
        FakeFiles files;
        const std::string sessions = "/home/me/.claude/sessions/";
        const std::string slice = std::string(Manager) + "app.slice/app-org.gnome.Terminal.slice/";
        AddCgroup(files, slice, 3, 100, 1000);
        files.Add(slice + "vte-spawn-1.scope/cgroup.procs", "20\n");
        files.Add("/proc/20/comm", "claude\n");
        files.Add("/proc/20/stat", "20 (claude) S 1 20 20 0 20 0 0 0 0 0 0 0 0 0 20 0 1 0 777 0\n");
        files.Add(sessions + "20.json", R"({"pid":20,"sessionId":"a-b","cwd":"/home/me/src","procStart":"777","status":"busy"})");
        // A window just opened, at its prompt: its shell is the foreground.
        files.Add(slice + "vte-spawn-2.scope/cgroup.procs", "30\n");
        files.Add("/proc/30/comm", "bash\n");
        files.Add("/proc/30/stat", "30 (bash) S 1 30 30 0 30\n");
        const auto units = ReadWith(AppProbe{files, Manager, sessions}).units;
        ASSERT_EQ(units.size(), 1u);
        EXPECT_TRUE(units[0].foreground.empty());
        // Claude is still seen there, for its lamp.
        EXPECT_EQ(units[0].claude.size(), 1u);
    }

    TEST(AppProbe, UsesAnAppImageDirIcon)
    {
        FakeFiles files;
        const std::string scope = std::string(Manager) + "app.slice/app-cursor-5.scope/";
        AddCgroup(files, scope, 1, 1, 1);
        files.Add(scope + "cgroup.procs", "5\n");
        files.AddLink("/proc/5/exe", "/tmp/.mount_CursorXXXX/usr/share/cursor/cursor");
        files.AddLink("/tmp/.mount_CursorXXXX/.DirIcon", "/tmp/.mount_CursorXXXX/co.anysphere.cursor.png");
        const auto units = ReadWith(AppProbe{files, Manager}).units;
        ASSERT_EQ(units.size(), 1u);
        EXPECT_EQ(units[0].iconFile, "/tmp/.mount_CursorXXXX/co.anysphere.cursor.png");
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
