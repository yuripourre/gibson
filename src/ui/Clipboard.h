#pragma once

// Copying text for pasting elsewhere.

#include <gtk/gtk.h>

#include <string>

namespace Gibson
{
    // Puts `text` on the clipboard of `widget`'s display.
    void CopyToClipboard(GtkWidget* widget, const std::string& text);
}
