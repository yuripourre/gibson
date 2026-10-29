#include "PressureProbe.h"

#include "MemoryParsers.h"

namespace Gibson
{
    void PressureProbe::Read(SystemSample& sample)
    {
        sample.memPressure = ParsePressure(m_files.Read("/proc/pressure/memory"));
        sample.cpuPressure = ParsePressure(m_files.Read("/proc/pressure/cpu"));
        sample.ioPressure = ParsePressure(m_files.Read("/proc/pressure/io"));
    }
}
