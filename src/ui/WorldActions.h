#pragma once

#include "AppContext.h"

#include <optional>
#include <string>
#include <vector>

namespace Gibson
{
    // Building the world: adding, editing and removing objects, and running
    // command objects.
    class WorldActions
    {
    public:
        explicit WorldActions(AppContext& app);

        // The world object shown as `uri`, when in the world.
        const WorldObject* ObjectFor(const std::string& uri) const;
        // Places objects near `near` (or in front of everything) on free spots.
        void AddObjects(std::vector<WorldObject> objects, std::optional<Vec3> near);
        void AddFiles(bool folders);
        void AddUrl();
        void AddCommand();
        void EditObject(const std::string& uri);
        void RemoveObject(const std::string& uri);
        // Adds a room's entry (or the room itself) to the world.
        void PinToWorld(const std::string& uri);
        void RunCommand(const std::string& id);
        // "url|name|address", "command|name|command line|folder" or "path|uri".
        void AddToWorld(const std::string& spec);
        void DropModels(std::vector<std::string> uris, std::optional<Vec3> near, int targetIndex);
        void AssignFile(const std::string& uri, bool folders);
        void AssignUrl(const std::string& uri);
        void AssignCommand(const std::string& uri);
        void ChangeLook(const std::string& uri);
        void DefaultLook(const std::string& uri);

    private:
        void ApplyImportedModel(const ImportResult& result, std::optional<Vec3> near, int targetIndex, const std::string& defaultName);
        void FinishAssign(WorldObject icon, WorldObject updated, const std::string& selectUri);

        AppContext& m_app;
    };
}
