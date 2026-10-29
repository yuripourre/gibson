#pragma once

// What is shown on top of a block: a picture of the file, or its app's icon.

#include "Entry.h"

#include <gio/gio.h>

#include <string>

namespace Gibson
{
    // A cached thumbnail when there is a valid one, else the file itself when
    // it is small enough (8 MB) to decode quickly, else nothing.
    std::string ThumbnailFor(GFileInfo* info, GFile* file);

    // A launcher's icon: an icon file goes in `entry.thumb`, a themed icon's
    // name in `entry.icon` (to be looked up later, on the main thread, where
    // the icon theme lives).
    void FillAppIcon(Entry& entry, GFile* file);
}
