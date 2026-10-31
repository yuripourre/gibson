#pragma once

#include "Entry.h"

#include <gtk/gtk.h>

#include <functional>
#include <map>
#include <string>
#include <vector>

namespace Gibson
{
    // Launchers' themed icons become files the thumbnail loader can read,
    // looked up in `display`'s icon theme (main thread only).
    void ResolveAppIcons(std::vector<Entry>& entries, GdkDisplay* display);

    // The themed icon file of the app with launcher `desktopId` ("org.gnome.Terminal"),
    // or empty when it has none.
    std::string DesktopIconFile(const std::string& desktopId, GdkDisplay* display);

    // The picture for a building. `id` is a desktop id, a command name, or a
    // file path; `file` is a picture found beside the process; `fallback` is
    // the app's desktop id when `id` has no picture. A path in `icons` wins.
    // `desktop` looks up a launcher icon, `exists` says a path is a file.
    std::string ChooseAppIcon(const std::string& id, const std::string& file, const std::string& fallback,
        const std::map<std::string, std::string>& icons, const std::function<std::string(const std::string&)>& desktop,
        const std::function<bool(const std::string&)>& exists);

    // ChooseAppIcon with the icon theme of `display` and the real filesystem.
    std::string AppIconPath(const std::string& id, const std::string& file, const std::string& fallback,
        const std::map<std::string, std::string>& icons, GdkDisplay* display);
}
