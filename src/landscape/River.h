#pragma once

#include "LandParts.h"
#include "SystemMonitor.h"

#include <string>
#include <vector>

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
        // How troubled the traffic is (RetransmitStrain), quantized: the
        // water turns amber.
        float strain{};
    };

    // 0 below 1% of segments retransmitted, 1 from 10%.
    float RetransmitStrain(float retransmit);

    // The river channel's far edge (z). Fixed for a
    // district; traffic does not move it. Same value BuildRiver returns.
    float RiverFarEdge(const District& district);

    // The channel's near edge (z), toward the obelisk: the disk wall and the
    // other computers stand in front of it.
    float RiverNearEdge(const District& district);

    // The river behind the obelisk: download lane nearer, upload lane behind,
    // growing apart from the middle of a channel that is always as wide as
    // both in flood, reaching well past the world. Returns the channel's far
    // edge (z); it does not depend on the traffic.
    float BuildRiver(const District& district, const RiverLanes& lanes, const SystemSnapshot& snapshot, size_t hosts, bool dark,
        LandGeometry& out);

    // Where the lamp post in `slot` stands on the near bank (x), and the row's z.
    float LinkPostX(const District& district, size_t slot);
    float LinkPostZ(const District& district);
    // The gap between neighbouring lamp posts.
    inline constexpr float LinkPostStep = 1.6f;

    // A post per network interface on the river's near bank, right of the
    // middle, in `slots` (names by place, AssignSlots): the lamp is lit while
    // up, blue for a VPN, dark when down; the name lies in front.
    void BuildLinks(const District& district, const std::vector<std::string>& slots, const std::vector<NetLink>& links, bool dark,
        LandGeometry& out);
}
