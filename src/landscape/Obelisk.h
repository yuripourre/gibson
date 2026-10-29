#pragma once

#include "LandParts.h"
#include "SystemMonitor.h"

#include <vector>

namespace Gibson
{
    // The obelisk: a plinth, one ring per core (`cores`, quantized load 0..1),
    // wider and hotter with load, and a cap; its label shows the quantized
    // `cpu` and `memory`, its hover card the exact `snapshot`. `horizon` tints
    // the cap.
    void BuildObelisk(const District& district, const std::vector<float>& cores, float cpu, float memory, const SystemSnapshot& snapshot,
        Vec3 horizon, bool dark, LandGeometry& out);

    // A pylon per listening port (at most 16) on an arc in front of the
    // obelisk, each with its number on a standing sign.
    void BuildSockets(const District& district, const std::vector<int>& listening, bool dark, LandGeometry& out);
}
