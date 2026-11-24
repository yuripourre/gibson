#pragma once

#include "AppsPart.h"
#include "LandPart.h"
#include "LinksPart.h"
#include "NeighbourParts.h"
#include "PeersPart.h"
#include "SkyPart.h"
#include "StocksPart.h"
#include "SymlinksPart.h"
#include "WebPart.h"

#include <memory>
#include <vector>

namespace Gibson
{
    // The parts the landscape ships with, in the order they run, and the few
    // the landscape talks to directly (they stay owned by `parts`). To add a
    // part to every landscape, add it to MakeBuiltinParts(); a test or a
    // plugin can use Landscape::AddPart instead.
    struct BuiltinParts
    {
        std::vector<std::unique_ptr<LandPart>> parts;
        SkyPart* sky{};
        SymlinksPart* symlinks{};
        AppsPart* apps{};
        PeersPart* peers{};
        WebPart* web{};
        StocksPart* stocks{};
        NeighboursPart* neighbours{};
        LinksPart* links{};
    };

    BuiltinParts MakeBuiltinParts();
}
