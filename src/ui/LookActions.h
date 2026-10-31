#pragma once

#include "AppContext.h"
#include "actions/ActionRegistry.h"

#include <optional>
#include <string>
#include <vector>

namespace Gibson
{
    // The 3D look of world objects: giving one a model, going back to the
    // default, and 3D files dropped on the world.
    class LookActions
    {
    public:
        explicit LookActions(AppContext& app);

        void ChangeLook(const std::string& uri);
        void DefaultLook(const std::string& uri);
        // Imports each model in turn; the first goes to the object at `targetIndex` (if any), the rest become icons.
        void DropModels(std::vector<std::string> uris, std::optional<Vec3> near, int targetIndex);

        // change-look, default-look.
        void Register(ActionRegistry& actions);

    private:
        void ApplyImportedModel(const ImportResult& result, std::optional<Vec3> near, int targetIndex, const std::string& defaultName);

        AppContext& m_app;
    };
}
