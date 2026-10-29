#pragma once

#include "Entry.h"

#include <gtk/gtk.h>

#include <vector>

namespace Gibson
{
    // Launchers' themed icons become files the thumbnail loader can read,
    // looked up in `display`'s icon theme (main thread only).
    void ResolveAppIcons(std::vector<Entry>& entries, GdkDisplay* display);
}
