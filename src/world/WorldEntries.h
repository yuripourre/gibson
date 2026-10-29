#pragma once

#include "FsService.h"
#include "World.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace Gibson
{
    // The world's place in the breadcrumb, and how command objects are known
    // (they point at nothing on disk).
    constexpr const char* WorldUri = "gibson:world";
    constexpr const char* CommandScheme = "gibson-command:";

    std::string CommandUri(const std::string& id);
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
    WorldEntries EntriesForObjects(const std::vector<WorldObject>& objects, std::vector<Entry> stats);

    // "url|name|address", "command|name|command line|folder" or "path|uri".
    std::optional<WorldObject> ParseWorldSpec(const std::string& spec);

    // What dropped items become: file uris and absolute paths are paths, other
    // addresses are links; anything else is skipped.
    std::vector<WorldObject> ObjectsForDrop(const std::vector<std::string>& items);
}
