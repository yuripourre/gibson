#pragma once

#include "Probe.h"

#include <optional>
#include <string>
#include <string_view>

namespace Gibson
{
    // A temperature sensor's label that means the whole CPU package:
    // "Package id 0" (Intel coretemp) or "Tctl"/"Tdie" (AMD k10temp).
    bool IsPackageLabel(std::string_view label);

    // The CPU package's temperature (hwmon) and how often it throttled
    // (thermal_throttle). The sensor is looked for once.
    class ThermalProbe : public Probe
    {
    public:
        explicit ThermalProbe(const HostFiles& files)
            : m_files{files}
        {
        }
        void Read(SystemSample& sample) override;

    private:
        std::string FindSensor() const;

        const HostFiles& m_files;
        // The sensor's input file; empty when there is none.
        std::optional<std::string> m_sensor;
    };
}
