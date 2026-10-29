#pragma once

#include <optional>
#include <string>
#include <vector>

namespace Gibson
{
    // One step of the breadcrumb: a folder (or the world) and what to call it.
    struct Folder
    {
        std::string uri;
        std::string name;
    };

    // The folders from Home, or the file system's root, down to `uri`. A
    // folder under `home` starts at "Home"; others start at "/" (or the
    // remote root). The last folder is called `name` when given, unless it
    // is Home itself.
    std::vector<Folder> AncestorChain(const std::string& uri, const std::string& name, const std::string& home);

    // Where going up from `stack` leads. The bottom of the stack is the world
    // and the rest a chain from AncestorChain: one folder up, except that the
    // chain's top (Home, or a root) climbs to its real parent, and a root
    // with no parent returns to the world.
    std::vector<Folder> ParentStack(const std::vector<Folder>& stack, const std::string& home);

    // The longest common start of `a` and `b`, cut back to whole UTF-8 characters.
    std::string CommonPrefix(const std::string& a, const std::string& b);

    // Completes the folder name being typed at the end of `text` (a path,
    // relative to `cwd`, or starting with ~) to what the matching folders
    // share, ending in a slash once only one matches. Hidden folders count
    // once the name starts with a dot. Nullopt when no folder matches.
    std::optional<std::string> CompleteFolderPath(const std::string& text, const std::string& cwd);
}
