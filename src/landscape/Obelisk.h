#pragma once

#include "LandParts.h"
#include "SystemMonitor.h"

#include <set>
#include <string>
#include <vector>

namespace Gibson
{
    // Listening ports shown at once.
    constexpr size_t MaxListening = 16;

    // What the obelisk shows, quantized so that jitter never redraws.
    struct ObeliskState
    {
        // Load per core and overall (0..1).
        std::vector<float> cores;
        float cpu{};
        // The package's temperature in whole steps (0 without a sensor).
        int celsius{};
        // The CPU stall level for Pressure (StallLevel).
        float stall{};
        bool throttling{};
    };

    // 0 at 45 °C or below, 1 at 95 °C or above.
    float HeatOf(double celsius);

    // The obelisk, the CPU: a stepped pyramid on a plinth, ringed by a pillar
    // per core that stands taller and hotter with load. The pyramid glows
    // with the package's heat (with the load when there is no sensor), the
    // plinth reddens as tasks stall waiting for CPU, and a red dashed ring
    // goes round it while the CPU throttles. Its label shows the load and
    // temperature; the hover cards hold the exact `snapshot`.
    void BuildObelisk(const District& district, const ObeliskState& state, const SystemSnapshot& snapshot, bool dark, LandGeometry& out);

    // A plate on a post per listening port, on an arc in front of the
    // obelisk, with the port number painted on its face. `slots` are port
    // numbers by place (AssignSlots), empty where a place is free, so a port
    // keeps its place while others come and go. Ports in `exposed` (reachable
    // from other machines) are amber, the rest green.
    void BuildSockets(const District& district, const std::vector<std::string>& slots, const std::set<std::string>& exposed, bool dark,
        LandGeometry& out);
}
