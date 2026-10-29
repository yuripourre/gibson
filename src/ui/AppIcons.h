#pragma once

#include "Entry.h"

#include <gtk/gtk.h>

#include <vector>

namespace Gibson
{
    // Launchers' themed icons become files the thumbnail loader can read,
    // looked up in `display`'s icon theme (main thread only).
    void ResolveAppIcons(std::vector<Entry>& entries, GdkDisplay* display);

    // The themed icon file of the app with launcher `desktopId` ("org.gnome.Terminal"),
    // or empty when it has none.
    std::string DesktopIconFile(const std::string& desktopId, GdkDisplay* display);
}
