#include "AppIcons.h"

namespace Gibson
{
    namespace
    {
        // Looked up at the thumbnail tile size.
        constexpr int IconSize = 128;
    }

    void ResolveAppIcons(std::vector<Entry>& entries, GdkDisplay* display)
    {
        GtkIconTheme* theme = gtk_icon_theme_get_for_display(display);
        for (Entry& entry : entries)
        {
            if (!entry.thumb.empty() || entry.icon.empty())
            {
                continue;
            }
            g_autoptr(GIcon) icon = g_icon_new_for_string(entry.icon.c_str(), nullptr);
            if (icon == nullptr)
            {
                continue;
            }
            g_autoptr(GtkIconPaintable) paintable =
                gtk_icon_theme_lookup_by_gicon(theme, icon, IconSize, 1, GTK_TEXT_DIR_NONE, static_cast<GtkIconLookupFlags>(0));
            g_autoptr(GFile) file = paintable ? gtk_icon_paintable_get_file(paintable) : nullptr;
            g_autofree char* path = file ? g_file_get_path(file) : nullptr;
            if (path != nullptr)
            {
                entry.thumb = path;
            }
        }
    }
}
