#pragma once

// The right-click menu.

#include "FileFormat.h"

#include <gtk/gtk.h>

namespace Gibson
{
    // A native popover menu at (x, y) in `overlay`'s coordinates, a section
    // per group. Items activate "scene.<action>", which the window provides.
    void ShowContextMenu(GtkWidget* overlay, double x, double y, const Menu& menu);
}
