#pragma once

// What everything shows: an entry in the world or a room, as plain data.

#include <string>

namespace Gibson
{
    enum class Kind
    {
        Folder,
        Image,
        Video,
        Audio,
        Document,
        Code,
        Archive,
        App,
        Other,
        // World-only kinds: a web address and a shell command.
        Link,
        Command,
    };

    struct Entry
    {
        std::string name;
        // Collation key (natural order, like the file manager), built off the main thread.
        std::string sortKey;
        std::string uri;
        Kind kind{Kind::Other};
        double size{};
        // Seconds since the epoch.
        double mtime{};
        // Folders only, capped at 100.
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
        // Rooms only: the doorway back up to the parent folder (or the world).
        bool parentDoor{};
    };
}
