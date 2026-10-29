#include "CpuProbe.h"

#include "CpuParsers.h"

namespace Gibson
{
    void CpuProbe::Read(SystemSample& sample)
    {
        sample.cpu = ParseCpuStat(m_files.Read("/proc/stat"));
    }
}
