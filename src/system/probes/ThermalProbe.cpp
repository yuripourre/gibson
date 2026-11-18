#include "ThermalProbe.h"

#include "Text.h"

namespace Gibson
{
    namespace
    {
        constexpr const char* Hwmon = "/sys/class/hwmon/";
        constexpr const char* Throttles = "/sys/devices/system/cpu/cpu0/thermal_throttle/package_throttle_count";
    }

    bool IsPackageLabel(std::string_view label)
    {
        return label.starts_with("Package id") || label == "Tctl" || label == "Tdie";
    }

    std::string ThermalProbe::FindSensor() const
    {
        for (const std::string& device : m_files.List(Hwmon))
        {
            const std::string dir = Hwmon + device + "/";
            for (const std::string& name : m_files.List(dir))
            {
                if (!name.starts_with("temp") || !name.ends_with("_label"))
                {
                    continue;
                }
                const std::vector<std::string> label = Lines(m_files.Read(dir + name));
                if (!label.empty() && IsPackageLabel(label.front()))
                {
                    return dir + name.substr(0, name.size() - 6) + "_input";
                }
            }
        }
        return {};
    }

#ifndef _WIN32
    void ThermalProbe::Read(SystemSample& sample)
    {
        if (!m_sensor)
        {
            m_sensor = FindSensor();
        }
        sample.packageTemp = m_sensor->empty() ? 0 : static_cast<double>(ToNumber(m_files.Read(*m_sensor))) / 1000;
        sample.throttles = ToNumber(m_files.Read(Throttles));
    }
#endif
}
