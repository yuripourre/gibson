#pragma once

#include "Culling.h"
#include "Layout.h"

#include <cstdint>
#include <vector>

namespace Gibson
{
    // The scene's blocks in runs for culling: a grid row's blocks lie next to
    // each other, so a row is one range; placed entries (no grid) get one each.
    struct CullRanges
    {
        std::vector<InstanceRange> ranges;
        // Which range holds each entry.
        std::vector<int> rangeOf;
    };

    // The box an entry's blocks stay inside, lifted, hovered or growing in,
    // for its instances starting at `first`.
    InstanceRange ItemRange(const Item& item, uint32_t first);

    // `firstInstance[i]` is where entry i's instances start.
    CullRanges BuildCullRanges(const Layout& layout, const std::vector<int>& firstInstance);
}
