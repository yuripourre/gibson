#pragma once

#include <gtk/gtk.h>

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace Gibson
{
    struct MenuContext
    {
        bool onItem;
        bool isFolder;
        bool canGoUp;
        // In the world (rather than inside a folder), and what the item is there.
        bool inWorld{};
        bool isUrl{};
        bool isCommand{};
        bool walking{};
        // A room's doorway back up.
        bool isDoor{};
    };

    // A native popover menu at (x, y) in `parent`'s coordinates. Items activate
    // "scene.*" actions, which the window provides.
    void ShowContextMenu(GtkWidget* parent, double x, double y, const MenuContext& context);

    // Asks for a file name. `selectStem` preselects the text before the
    // extension, as file managers do on rename. `done` gets nullopt on cancel.
    void AskForName(GtkWindow* parent, const std::string& title, const std::string& confirmLabel,
        const std::string& initial, bool selectStem, std::function<void(std::optional<std::string>)> done);

    // Asks for a folder (or file) to go to, as a path or uri. Tab completes
    // folder names; relative paths complete from `cwd`.
    void AskForLocation(GtkWindow* parent, const std::string& title, const std::string& initial, const std::string& cwd,
        std::function<void(std::optional<std::string>)> done);

    struct Field
    {
        std::string label;
        std::string initial;
        std::string placeholder;
        bool required{true};
    };

    // A small form, one entry per field. `done` gets the values in order, or
    // nullopt on cancel; confirming needs every required field filled in.
    void AskForFields(GtkWindow* parent, const std::string& title, const std::string& confirmLabel,
        std::vector<Field> fields, std::function<void(std::optional<std::vector<std::string>>)> done);

    void CopyToClipboard(GtkWidget* widget, const std::string& text);
}
