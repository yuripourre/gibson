#include "CpuProbe.h"

#include "CpuParsers.h"

namespace Gibson
{
#ifndef _WIN32
    void CpuProbe::Read(SystemSample& sample)
    {
        sample.cpu = ParseCpuStat(m_files.Read("/proc/stat"));
    }
#endif
}
