#pragma once

// What is shown on top of a block: a picture of the file, or its app's icon.

#include "Entry.h"

#include <gio/gio.h>

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Gibson
{
    // A cached thumbnail when there is a valid one, else the file itself when
    // it is small enough (8 MB) to decode quickly, else nothing.
    std::string ThumbnailFor(GFileInfo* info, GFile* file);

    // A launcher's icon: an icon file goes in `entry.thumb`, a themed icon's
    // name in `entry.icon` (to be looked up later, on the main thread, where
    // the icon theme lives).
    void FillAppIcon(Entry& entry, GFile* file);

    // The first program in a shell command line (basename only), or empty.
    std::string CommandProgramBasename(std::string_view command);

    // Which candidate shares `program`'s executable name; only a shown candidate
    // wins (each pair is executable basename, shown in menus).
    std::optional<size_t> PickCommandAppCandidate(std::string_view program,
        const std::vector<std::pair<std::string, bool>>& candidates);

    // A command object: the icon of the desktop app that runs that program.
    void FillCommandAppIcon(Entry& entry, std::string_view command);
}
