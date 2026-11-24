#include "CpuProbe.h"

#include "CpuParsers.h"

namespace Gibson
{
#if !defined(_WIN32) && !defined(__APPLE__)
    void CpuProbe::Read(SystemSample& sample)
    {
        sample.cpu = ParseCpuStat(m_files.Read("/proc/stat"));
    }
#endif
}
