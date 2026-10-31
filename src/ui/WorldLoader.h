#pragma once

#include "AppContext.h"
#include "WorldEntries.h"

#include <functional>
#include <string>
#include <vector>

namespace Gibson
{
    // Gets what the world needs before it can be shown: the files its objects
    // point at, the entries made from them, and the 3D models they use.
    class WorldLoader
    {
    public:
        explicit WorldLoader(AppContext& app)
            : m_app{app}
        {
        }

        using Done = std::function<void(WorldEntries)>;

        // Everything: the files, the entries, and the models. `current` says whether
        // the result is still wanted when it is ready; `done` is skipped when not.
        void Load(std::vector<WorldObject> objects, std::function<bool()> current, Done done);

        // The steps, for callers that need to do something in between.
        void Stat(const std::vector<WorldObject>& objects, std::function<void(std::vector<Entry>)> done);
        WorldEntries Scene(const std::vector<WorldObject>& objects, std::vector<Entry> stats) const;
        void LoadModels(WorldEntries world, const std::vector<WorldObject>& objects, std::function<bool()> current, Done done);

        // The models the objects use, each once, in order.
        static std::vector<std::string> ModelKeys(const std::vector<WorldObject>& objects);

    private:
        AppContext& m_app;
    };
}
