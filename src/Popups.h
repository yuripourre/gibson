#pragma once

#include <gtk/gtk.h>

#include <functional>
#include <optional>
#include <string>

namespace Gibson
{
    struct MenuContext
    {
        bool onItem;
        bool isFolder;
        bool canGoUp;
    };

    // A native popover menu at (x, y) in `parent`'s coordinates. Items activate
    // "scene.*" actions, which the window provides.
    void ShowContextMenu(GtkWidget* parent, double x, double y, const MenuContext& context);

    // Asks for a file name. `selectStem` preselects the text before the
    // extension, as file managers do on rename. `done` gets nullopt on cancel.
    void AskForName(GtkWindow* parent, const std::string& title, const std::string& confirmLabel,
        const std::string& initial, bool selectStem, std::function<void(std::optional<std::string>)> done);

    void CopyToClipboard(GtkWidget* widget, const std::string& text);
}
