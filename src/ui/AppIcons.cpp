#include "AppIcons.h"

#include <gio/gdesktopappinfo.h>

namespace Gibson
{
    namespace
    {
        // Looked up at the thumbnail tile size.
        constexpr int IconSize = 128;
    }

    namespace
    {
        std::string IconFile(GtkIconTheme* theme, GIcon* icon)
        {
            g_autoptr(GtkIconPaintable) paintable =
                gtk_icon_theme_lookup_by_gicon(theme, icon, IconSize, 1, GTK_TEXT_DIR_NONE, static_cast<GtkIconLookupFlags>(0));
            g_autoptr(GFile) file = paintable ? gtk_icon_paintable_get_file(paintable) : nullptr;
            g_autofree char* path = file ? g_file_get_path(file) : nullptr;
            return path ? path : "";
        }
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
            if (icon != nullptr)
            {
                entry.thumb = IconFile(theme, icon);
            }
        }
    }

    std::string DesktopIconFile(const std::string& desktopId, GdkDisplay* display)
    {
        g_autoptr(GDesktopAppInfo) info = g_desktop_app_info_new((desktopId + ".desktop").c_str());
        GIcon* icon = info ? g_app_info_get_icon(G_APP_INFO(info)) : nullptr;
        return icon ? IconFile(gtk_icon_theme_get_for_display(display), icon) : "";
    }
}
