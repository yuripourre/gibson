#pragma once

#include "LandParts.h"
#include "SystemMonitor.h"

#include <string>

namespace Gibson
{
    // Log scales: 32 kB/s is a trickle, 10 MB/s a flood. Below a trickle the
    // lane stays thin and still, so background chatter costs no frames.
    float LaneWidth(double rate);
    float LaneSpeed(double rate);
    std::string RateText(double rate);

    struct RiverLanes
    {
        // Quantized widths, and speeds in units per second.
        float downWidth, upWidth;
        float downSpeed, upSpeed;
    };

    // The river behind the obelisk: download lane nearer, upload lane behind,
    // on a bed, reaching well past the world. Returns the bed's far edge (z),
    // where the wall starts.
    float BuildRiver(const District& district, const RiverLanes& lanes, const SystemSnapshot& snapshot, size_t hosts, bool dark,
        LandGeometry& out);
}
