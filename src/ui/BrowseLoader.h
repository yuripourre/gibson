#pragma once

#include "AppContext.h"
#include "Places.h"
#include "WorldLoader.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace Gibson
{
    // What to load to show a folder as a room next to the world.
    struct BrowseRequest
    {
        // The folder to list.
        std::string uri;
        // The world's objects, shown behind the folder pad.
        std::vector<WorldObject> objects;
        // The folder to go up to (the pad's door).
        Folder up;
        float padCenterX{};
        float padBackZ{};
    };

    // Gets a folder's listing and the world behind it, and composes the scene.
    class BrowseLoader
    {
    public:
        BrowseLoader(AppContext& app, WorldLoader& world)
            : m_app{app}
            , m_world{world}
        {
        }

        // The scene, or nothing and why not. Neither is called once `current` says no.
        using Done = std::function<void(std::optional<BrowseScene> scene, const std::string& error)>;
        void Load(BrowseRequest request, std::function<bool()> current, Done done);

    private:
        AppContext& m_app;
        WorldLoader& m_world;
    };
}
