#pragma once

// What everything shows: an entry in the world or a room, as plain data.

#include <cstdint>
#include <memory>
#include <string>

namespace Gibson
{
    struct ModelMesh;
    // A format in a FormatRegistry; 0 is always its fallback.
    using FormatId = uint16_t;

    // The world's place in the breadcrumb (a gateway out of a top-level room leads here).
    constexpr const char* WorldUri = "gibson:world";

    struct Entry
    {
        std::string name;
        // Collation key (natural order, like the file manager), built off the main thread.
        std::string sortKey;
        std::string uri;
        // What it is: a file format, a web link, a command or a gateway.
        FormatId format{};
        double size{};
        // Seconds since the epoch.
        double mtime{};
        // Containers (folders) only, capped at 100.
        int childCount{};
        // An image to show on top of the block: a cached thumbnail or the file itself.
        std::string thumb;
        // Launchers only: their app's themed icon (g_icon_to_string), when `thumb`
        // is not already a file. Resolved against the icon theme on the main thread.
        std::string icon;
        // Where a symbolic link points (as written in the link), or empty.
        std::string symlinkTarget;
        // World objects only: the object's id, and whether its file is gone.
        std::string id;
        bool missing{};
        // Custom 3D look: cache key and loaded mesh (world presentation).
        std::string model;
        std::shared_ptr<const ModelMesh> mesh;
    };
}
