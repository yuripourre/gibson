#include "MemoryProbe.h"

#include "MemoryParsers.h"
#include "Text.h"

namespace Gibson
{
#if !defined(_WIN32) && !defined(__APPLE__)
    void MemoryProbe::Read(SystemSample& sample)
    {
        const MemInfo memory = ParseMeminfo(m_files.Read("/proc/meminfo"));
        sample.memTotal = memory.total;
        sample.memAvailable = memory.available;
        sample.swapTotal = memory.swapTotal;
        sample.swapFree = memory.swapFree;
        sample.oomKills = ValueOf(m_files.Read("/proc/vmstat"), "oom_kill");
    }
#endif
}
