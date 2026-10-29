#pragma once

#include "AppContext.h"

namespace Gibson
{
    // Switches between orbiting and walking (unless a flight is under way).
    void ToggleWalk(AppContext& app);
}
