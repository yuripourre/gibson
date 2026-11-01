#pragma once

#include "EntryAnimations.h"
#include "Instances.h"
#include "Layout.h"

#include <vector>

namespace Gibson
{
    // A picture's place in the thumbnail atlas, for one entry.
    struct Thumb
    {
        int entry;
        float u0, v0, u1, v1;
        // Width over height.
        float aspect;
    };

    // Each picture on its block as an upright billboard facing the camera.
    std::vector<QuadInstance> BuildThumbQuads(const Layout& layout, const EntryAnimations& anims, const std::vector<Thumb>& thumbs);
}
