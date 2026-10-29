#include "Clipboard.h"

namespace Gibson
{
    void CopyToClipboard(GtkWidget* widget, const std::string& text)
    {
        gdk_clipboard_set_text(gtk_widget_get_clipboard(widget), text.c_str());
    }
}
