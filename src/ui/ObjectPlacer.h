#pragma once

#include "AppContext.h"
#include "actions/ActionRegistry.h"
#include "kinds/ObjectKindUi.h"

#include <optional>
#include <string>
#include <vector>

namespace Gibson
{
    // Putting new objects into the world, on free spots: from the floor menu,
    // from a "url|..." spec, or by pinning a room.
    class ObjectPlacer
    {
    public:
        ObjectPlacer(AppContext& app, const ObjectKindUiRegistry& kindUis);

        // Places objects near `near` (or in front of everything) on free spots.
        void AddObjects(std::vector<WorldObject> objects, std::optional<Vec3> near);
        // A file or folder picker, then the picks become objects.
        void AddFiles(bool folders);
        // Asks for a new object of this kind (its ObjectKindUi), then places it.
        void AddAsking(const std::string& kind);
        // Adds a room (or its entry) to the world.
        void PinToWorld(const std::string& uri);
        // "url|name|address", "command|name|command line|folder" or "path|uri".
        void AddSpec(const std::string& spec);

        // add-file, add-folder, add-to-world, and add-<kind> for each kind that can ask.
        void Register(ActionRegistry& actions);

    private:
        AppContext& m_app;
        const ObjectKindUiRegistry& m_kindUis;
    };
}
