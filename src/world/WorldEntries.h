#pragma once

#include "FormatNames.h"
#include "Entry.h"
#include "FormatRegistry.h"
#include "ModelMesh.h"
#include "World.h"

#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Gibson
{
    // How command objects are known (they point at nothing on disk).
    constexpr const char* CommandScheme = "gibson-command:";
    constexpr const char* UnassignedScheme = "gibson-unassigned:";

    std::string CommandUri(const std::string& id);
    std::string UnassignedUri(const std::string& id);
    // Placed objects stand on a quarter-unit grid.
    float SnapToGrid(float coordinate);
    // What an object is known by in the scene: its file, its address or its command uri.
    std::string ObjectUri(const WorldObject& object);

    // The files and folders to look up for `objects`, in order.
    std::vector<std::string> PathTargets(const std::vector<WorldObject>& objects);

    struct WorldEntries
    {
        std::vector<Entry> entries;
        // Where each entry stands (x, z).
        std::vector<std::pair<float, float>> positions;
    };
    // The objects as entries, given the lookups of their PathTargets in order:
    // links show their host, and an object's own label wins over the file's name.
    WorldEntries EntriesForObjects(const std::vector<WorldObject>& objects, std::vector<Entry> stats, const FormatRegistry& formats);

    // Puts the way up out of the world first: a gateway to `uri` called
    // "↑ name", in front of the front row at its left end (at the origin
    // when the world is empty). Nothing when an object already points there.
    void AddGateway(WorldEntries& world, const std::string& uri, const std::string& name, const FormatRegistry& formats);

    // "url|name|address", "command|name|command line|folder" or "path|uri".
    std::optional<WorldObject> ParseWorldSpec(const std::string& spec);

    // What dropped items become: file uris and absolute paths are paths, other
    // addresses are links; anything else is skipped.
    std::vector<WorldObject> ObjectsForDrop(const std::vector<std::string>& items);

    struct SplitDrops
    {
        std::vector<std::string> models;
        std::vector<std::string> other;
    };
    SplitDrops SplitModelDrops(const std::vector<std::string>& items);
    void AttachMeshes(std::vector<Entry>& entries, const std::unordered_map<std::string, std::shared_ptr<const ModelMesh>>& meshes);
}
