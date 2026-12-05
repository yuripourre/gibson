#pragma once

// The right-click menu.

#include "FileFormat.h"

#include <gtk/gtk.h>

namespace Gibson
{
    // Where the menu's top-left corner goes, in the overlay's coordinates.
    struct MenuOrigin
    {
        int x{};
        int y{};

        bool operator==(const MenuOrigin&) const = default;
    };

    // Opens down and to the right of the pointer, flipping toward the pointer
    // when that would leave the overlay. A menu that fills the overlay sits at the origin.
    MenuOrigin MenuOriginAt(int pointerX, int pointerY, int menuWidth, int menuHeight, int boundsWidth, int boundsHeight);

    // The menu at (x, y) in `overlay`'s coordinates, a section per group.
    // Drawn in the window (a popup surface is slid to a screen corner on the
    // desktop). Items activate "scene.<action>", which the window provides.
    void ShowContextMenu(GtkWidget* overlay, double x, double y, const Menu& menu);
    void CloseContextMenu();
    bool ContextMenuOpen();
    // The uri the menu item just chosen acts on, when that item names one.
    // Empty when it acts on whatever was right-clicked. Cleared by the call.
    std::string TakeMenuActionUri();
}
