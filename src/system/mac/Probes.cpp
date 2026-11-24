// The probes that read /proc and /sys on Linux, from the kernel's own calls on
// macOS: Mach for the CPU and memory, sysctl for swap, the interfaces and TCP,
// getmntinfo for the disks. The rest (pressure, temperature, apps, containers,
// services, socket owners) keep the Linux versions, which find nothing here
// and leave their fields empty.

#include "probes/CpuProbe.h"
#include "probes/DiskProbe.h"
#include "probes/LinkProbe.h"
#include "probes/MemoryProbe.h"
#include "probes/NetworkProbe.h"

#include <ifaddrs.h>
#include <mach/mach.h>
#include <net/if.h>
#include <net/if_dl.h>
#include <net/if_media.h>
#include <net/if_types.h>
#include <net/route.h>
#include <netinet/in.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/socket.h>
#include <sys/sysctl.h>
#include <unistd.h>

#include <algorithm>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace Gibson
{
    namespace
    {
        // Busy and total ticks from one CPU's user, system, idle and nice counts.
        std::pair<uint64_t, uint64_t> BusyAndTotal(const natural_t ticks[CPU_STATE_MAX])
        {
            const uint64_t busy = static_cast<uint64_t>(ticks[CPU_STATE_USER]) + ticks[CPU_STATE_SYSTEM] + ticks[CPU_STATE_NICE];
            return {busy, busy + ticks[CPU_STATE_IDLE]};
        }

        template <typename T>
        bool ReadSysctl(const char* name, T& value)
        {
            size_t length = sizeof(value);
            return sysctlbyname(name, &value, &length, nullptr, 0) == 0 && length == sizeof(value);
        }

        // Interfaces macOS makes for itself (AirDrop, Continuity, 6to4, the
        // Thunderbolt bridge, the USB debug link): never a network to show.
        bool SystemInterface(std::string_view name)
        {
            for (std::string_view prefix : {"lo", "gif", "stf", "awdl", "llw", "anpi", "ap", "bridge", "XHC", "pktap", "iptap"})
            {
                if (name.starts_with(prefix))
                {
                    return true;
                }
            }
            return false;
        }

        bool IsWireless(int probe, const std::string& name)
        {
            ifmediareq media{};
            std::strncpy(media.ifm_name, name.c_str(), sizeof(media.ifm_name) - 1);
            return ioctl(probe, SIOCGIFMEDIA, &media) == 0 && IFM_TYPE(media.ifm_current) == IFM_IEEE80211;
        }

        // A whole disk's name from a slice's ("/dev/disk3s1s1" -> "disk3"), so the
        // APFS volumes sharing one container (and its free space) count once.
        std::string WholeDisk(std::string_view device)
        {
            if (device.starts_with("/dev/"))
            {
                device.remove_prefix(5);
            }
            const size_t slice = device.find('s', std::string_view("disk").size());
            return std::string(device.starts_with("disk") ? device.substr(0, slice) : device);
        }
    }

    void CpuProbe::Read(SystemSample& sample)
    {
        (void)m_files; // the Linux version's: nothing to read here.
        host_cpu_load_info_data_t load{};
        mach_msg_type_number_t count = HOST_CPU_LOAD_INFO_COUNT;
        if (host_statistics(mach_host_self(), HOST_CPU_LOAD_INFO, reinterpret_cast<host_info_t>(&load), &count) != KERN_SUCCESS)
        {
            return;
        }
        sample.cpu.push_back(BusyAndTotal(load.cpu_ticks));
        natural_t cores = 0;
        processor_info_array_t info = nullptr;
        mach_msg_type_number_t infoCount = 0;
        if (host_processor_info(mach_host_self(), PROCESSOR_CPU_LOAD_INFO, &cores, &info, &infoCount) != KERN_SUCCESS)
        {
            return;
        }
        const auto* perCore = reinterpret_cast<const processor_cpu_load_info_data_t*>(info);
        for (natural_t i = 0; i < cores; ++i)
        {
            sample.cpu.push_back(BusyAndTotal(perCore[i].cpu_ticks));
        }
        vm_deallocate(mach_task_self(), reinterpret_cast<vm_address_t>(info), infoCount * sizeof(integer_t));
    }

    void MemoryProbe::Read(SystemSample& sample)
    {
        (void)m_files; // the Linux version's: nothing to read here.
        uint64_t total = 0;
        if (!ReadSysctl("hw.memsize", total))
        {
            return;
        }
        sample.memTotal = static_cast<double>(total);
        vm_statistics64_data_t vm{};
        mach_msg_type_number_t count = HOST_VM_INFO64_COUNT;
        vm_size_t page = 0;
        if (host_page_size(mach_host_self(), &page) == KERN_SUCCESS &&
            host_statistics64(mach_host_self(), HOST_VM_INFO64, reinterpret_cast<host_info64_t>(&vm), &count) == KERN_SUCCESS)
        {
            // What can be had without paging out: free, plus the cache macOS
            // drops first (inactive and speculative pages).
            const uint64_t pages = static_cast<uint64_t>(vm.free_count) + vm.inactive_count + vm.speculative_count;
            sample.memAvailable = std::min(static_cast<double>(pages * page), sample.memTotal);
        }
        xsw_usage swap{};
        if (ReadSysctl("vm.swapusage", swap))
        {
            sample.swapTotal = static_cast<double>(swap.xsu_total);
            sample.swapFree = static_cast<double>(swap.xsu_avail);
        }
    }

    void DiskProbe::Read(SystemSample& sample)
    {
        (void)m_files; // the Linux version's: nothing to read here.
        struct statfs* mounts = nullptr;
        const int count = getmntinfo(&mounts, MNT_NOWAIT);
        std::set<std::string> disks;
        // The root first: it is the disk people mean, and the Data volume beside it shares its space.
        std::vector<const struct statfs*> order;
        for (int i = 0; i < count; ++i)
        {
            order.push_back(&mounts[i]);
        }
        std::stable_partition(order.begin(), order.end(), [](const struct statfs* fs) { return std::strcmp(fs->f_mntonname, "/") == 0; });
        for (const struct statfs* fs : order)
        {
            if (sample.mounts.size() >= MaxDisks)
            {
                break;
            }
            const bool local = (fs->f_flags & MNT_LOCAL) != 0;
            const bool system = std::strcmp(fs->f_mntonname, "/") != 0 && (fs->f_flags & MNT_DONTBROWSE) != 0;
            if (!local || system || fs->f_blocks == 0 || std::string_view(fs->f_mntfromname).find("/dev/") != 0)
            {
                continue;
            }
            const std::string disk = WholeDisk(fs->f_mntfromname);
            if (!disks.insert(disk).second)
            {
                continue;
            }
            const double block = static_cast<double>(fs->f_bsize);
            const double total = static_cast<double>(fs->f_blocks) * block;
            const double free = static_cast<double>(fs->f_bfree) * block;
            sample.mounts.push_back({fs->f_mntonname, disk, total, std::max(0.0, total - free)});
        }
    }

    void NetworkProbe::Read(SystemSample& sample)
    {
        (void)m_files; // the Linux version's: nothing to read here.
        // The interface list with 64-bit counters (getifaddrs' wrap at 4 GB).
        int query[] = {CTL_NET, PF_ROUTE, 0, 0, NET_RT_IFLIST2, 0};
        size_t length = 0;
        if (sysctl(query, 6, nullptr, &length, nullptr, 0) == 0 && length > 0)
        {
            std::vector<char> buffer(length);
            if (sysctl(query, 6, buffer.data(), &length, nullptr, 0) == 0)
            {
                for (size_t at = 0; at + sizeof(if_msghdr) <= length;)
                {
                    const auto* header = reinterpret_cast<const if_msghdr*>(buffer.data() + at);
                    if (header->ifm_msglen == 0)
                    {
                        break;
                    }
                    if (header->ifm_type == RTM_IFINFO2)
                    {
                        const auto* info = reinterpret_cast<const if_msghdr2*>(header);
                        char name[IF_NAMESIZE] = {};
                        if (if_indextoname(info->ifm_index, name) != nullptr)
                        {
                            const if_data64& data = info->ifm_data;
                            if (!std::string_view(name).starts_with("lo"))
                            {
                                sample.rx += data.ifi_ibytes;
                                sample.tx += data.ifi_obytes;
                            }
                            sample.linkFaults[name] = {data.ifi_ierrors + data.ifi_oerrors, data.ifi_iqdrops};
                        }
                    }
                    at += header->ifm_msglen;
                }
            }
        }
    }

    void LinkProbe::Read(SystemSample& sample)
    {
        (void)m_files; // the Linux version's: nothing to read here.
        ifaddrs* list = nullptr;
        if (getifaddrs(&list) != 0)
        {
            return;
        }
        struct Seen
        {
            bool up{};
            bool link{};
            bool ipv4{};
            bool ether{};
        };
        std::map<std::string, Seen> seen;
        for (const ifaddrs* entry = list; entry != nullptr; entry = entry->ifa_next)
        {
            if (entry->ifa_name == nullptr || entry->ifa_addr == nullptr)
            {
                continue;
            }
            Seen& one = seen[entry->ifa_name];
            one.up = one.up || ((entry->ifa_flags & IFF_UP) != 0 && (entry->ifa_flags & IFF_RUNNING) != 0);
            if (entry->ifa_addr->sa_family == AF_INET)
            {
                one.ipv4 = true;
            }
            else if (entry->ifa_addr->sa_family == AF_LINK)
            {
                one.link = true;
                one.ether = reinterpret_cast<const sockaddr_dl*>(entry->ifa_addr)->sdl_type == IFT_ETHER;
            }
        }
        freeifaddrs(list);
        const int probe = socket(AF_INET, SOCK_DGRAM, 0);
        for (const auto& [name, one] : seen)
        {
            if (!one.link || SystemInterface(name) || !ShowLink(name))
            {
                continue;
            }
            const bool wireless = one.ether && probe >= 0 && IsWireless(probe, name);
            // A tunnel only while it carries an IPv4 address: macOS keeps idle
            // utun ones for iCloud and the like. A wired port only while it is
            // on a network (a Mac has several Thunderbolt ones), Wi-Fi always.
            const bool vpn = !one.ether && (IsTunnelName(name) || name.starts_with("utun") || name.starts_with("ipsec"));
            if ((vpn && !one.ipv4) || (!vpn && !one.ether) || (one.ether && !wireless && !one.ipv4))
            {
                continue;
            }
            sample.links.push_back({name, one.up, vpn, wireless});
        }
        if (probe >= 0)
        {
            close(probe);
        }
        std::sort(sample.links.begin(), sample.links.end(), [](const auto& a, const auto& b) { return a.name < b.name; });
    }
}
