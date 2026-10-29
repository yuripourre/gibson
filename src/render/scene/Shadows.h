#pragma once

#include "EntryAnimations.h"
#include "Instances.h"
#include "Layout.h"

#include <vector>

namespace Gibson
{
    // A soft shadow under each entry, falling away from the sun, longer and
    // softer for taller (and lifted) blocks; none for entries still too small.
    std::vector<ShadowInstance> BuildShadows(const Layout& layout, const EntryAnimations& anims);
}
