#pragma once

#include "VecMath.h"

namespace Gibson
{
    struct SkyColors
    {
        // The horizon is also what the scene fades into.
        Vec3 horizon;
        Vec3 zenith;
    };

    // Memory in use warms the sky from calm through amber to red, swap hazes
    // it, and memory pressure darkens it. All three are 0..1.
    SkyColors SkyFor(bool dark, float memory, float swap, float pressure);
}
