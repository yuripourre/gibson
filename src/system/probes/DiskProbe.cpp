#include "DiskProbe.h"

#include "DiskParsers.h"

#include <set>

namespace Gibson
{
#if !defined(_WIN32) && !defined(__APPLE__)
    void DiskProbe::Read(SystemSample& sample)
    {
        std::set<std::string> devices;
        for (const MountLine& line : ParseMounts(m_files.Read("/proc/self/mounts")))
        {
            if (devices.count(line.device) || sample.mounts.size() >= MaxDisks)
            {
                continue;
            }
            const auto space = m_files.Space(line.path);
            if (!space)
            {
                continue;
            }
            devices.insert(line.device);
            // /dev/mapper/luks-… → dm-0, as /proc/diskstats names it.
            const std::string device = m_files.Resolve(line.device);
            sample.mounts.push_back({line.path, device.substr(device.rfind('/') + 1), space->total, space->used});
        }
        sample.sectors = ParseDiskstats(m_files.Read("/proc/diskstats"));
    }
#endif
}
