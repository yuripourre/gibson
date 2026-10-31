#pragma once

#include "AppContext.h"
#include "actions/ActionRegistry.h"
#include "kinds/ObjectKindUi.h"

#include <string>

namespace Gibson
{
    // Turning an unassigned icon into a file, a folder, or whatever else
    // a kind can ask for. The icon keeps its look and its place.
    class ObjectAssigner
    {
    public:
        ObjectAssigner(AppContext& app, const ObjectKindUiRegistry& kindUis);

        void AssignFile(const std::string& uri, bool folders);
        // Asks the kind (its ObjectKindUi) for the details, then assigns.
        void AssignAsking(const std::string& uri, const std::string& kind);

        // assign-file, assign-folder, and assign-<kind> for each kind that can ask.
        void Register(ActionRegistry& actions);

    private:
        // Keeps the icon's place and look in `updated`; merges into an object already pointing there.
        void Finish(const WorldObject& icon, WorldObject updated);

        AppContext& m_app;
        const ObjectKindUiRegistry& m_kindUis;
    };
}
