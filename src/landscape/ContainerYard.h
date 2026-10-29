#pragma once

#include "LandParts.h"
#include "SystemMonitor.h"

#include <string>
#include <vector>

namespace Gibson
{
    // Containers shown at once.
    constexpr size_t MaxContainers = 16;

    // A container in its place: quantized for drawing, exact for its hover
    // card. No name means the place is free.
    struct LandContainer
    {
        std::string name;
        float height{};
        float load{};
        RunningContainer exact;
    };

    // A container per place in two rows to the left of the obelisk, mirroring
    // the apps: long and low like a shipping container, as tall as its memory
    // (MemoryHeight), hotter with CPU, with a lid in its engine's color and
    // its mascot painted on the front (a whale for Docker, a seal for podman).
    void BuildContainers(const District& district, const std::vector<LandContainer>& containers, bool dark, LandGeometry& out);
}
