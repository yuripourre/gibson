#pragma once

#include "AppContext.h"

#include <string>

namespace Gibson
{
    // The world object shown as `uri`, when in the world (or pointing at a file in a room).
    const WorldObject* ObjectForUri(const AppContext& app, const std::string& uri);
}
