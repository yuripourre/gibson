#pragma once

#include "ProcParsers.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace Gibson
{
    // A temperature sensor's label that means the whole CPU package:
    // "Package id 0" (Intel coretemp) or "Tctl"/"Tdie" (AMD k10temp).
    bool IsPackageLabel(std::string_view label);

    // Interfaces not worth a post: loopback, bridges and container plumbing.
    bool ShowLink(std::string_view name);

    struct Thermal
    {
        // °C, 0 when there is no package sensor.
        double packageTemp{};
        // Times the package throttled since boot.
        uint64_t throttles{};
    };
    // Two tiny sysfs reads; the sensor is looked for once.
    Thermal ReadThermal();

    // The interfaces worth showing, with their state.
    std::vector<SystemSample::LinkState> ReadLinks();
}
