#pragma once

#include <map>
#include <string>

namespace Gibson
{
    // The kinds of world object that come with Gibson: the ids a WorldObject's
    // `kind` holds, and the type= line in world.ini. A new kind is an
    // ObjectKind registered in MakeBuiltinKinds, with its own id.
    namespace ObjectKinds
    {
        // A file, folder or symlink anywhere on disk (a shortcut, not a copy).
        constexpr const char* Path = "path";
        // A web address.
        constexpr const char* Url = "url";
        // A shell command line, run in a terminal.
        constexpr const char* Command = "command";
        // A 3D model icon with nothing assigned yet.
        constexpr const char* Unassigned = "unassigned";
    }

    // How command and unassigned objects are known (they point at nothing on disk).
    constexpr const char* CommandScheme = "gibson-command:";
    constexpr const char* UnassignedScheme = "gibson-unassigned:";

    struct WorldObject
    {
        std::string id;
        // The id of its ObjectKind.
        std::string kind{ObjectKinds::Path};
        // Label; empty for paths, which show the file's own name.
        std::string name;
        // File uri for paths, the address for urls.
        std::string target;
        // Commands only.
        std::string command;
        std::string cwd;
        // Shown to the computers paired with this one, to run there.
        bool shared{};
        // Cache key for a custom 3D look (see ModelStore).
        std::string model;
        float x{};
        float z{};
        // Whatever else a kind keeps in world.ini; saved and loaded as is.
        std::map<std::string, std::string> properties;
    };
}
