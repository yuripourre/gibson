#pragma once

// One-line dialogs: a name for a file or folder, a place to go to.

#include <gtk/gtk.h>

#include <functional>
#include <optional>
#include <string>

namespace Gibson
{
    // Asks for a file name. `selectStem` preselects the text before the
    // extension, as file managers do on rename. `done` gets nullopt on cancel.
    void AskForName(GtkWindow* parent, const std::string& title, const std::string& confirmLabel,
        const std::string& initial, bool selectStem, std::function<void(std::optional<std::string>)> done);

    // Asks for a folder (or file) to go to, as a path or uri. Tab completes
    // folder names; relative paths complete from `cwd`.
    void AskForLocation(GtkWindow* parent, const std::string& title, const std::string& initial, const std::string& cwd,
        std::function<void(std::optional<std::string>)> done);
}
