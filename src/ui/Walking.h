#pragma once

#include "AppContext.h"
#include "actions/ActionRegistry.h"

namespace Gibson
{
    // Switches between orbiting and walking (unless a flight is under way).
    void ToggleWalk(AppContext& app);

    // walk.
    void RegisterWalkAction(ActionRegistry& actions, AppContext& app);
}
