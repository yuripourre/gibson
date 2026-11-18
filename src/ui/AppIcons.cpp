#include "AppIcons.h"

#ifndef _WIN32
#include <gio/gdesktopappinfo.h>
#endif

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
#ifdef _WIN32
        (void)desktopId;
        (void)display;
        return {};
#else
        g_autoptr(GDesktopAppInfo) info = g_desktop_app_info_new((desktopId + ".desktop").c_str());
        GIcon* icon = info ? g_app_info_get_icon(G_APP_INFO(info)) : nullptr;
        return icon ? IconFile(gtk_icon_theme_get_for_display(display), icon) : "";
#endif
    }

    std::string ChooseAppIcon(const std::string& id, const std::string& file, const std::string& fallback,
        const std::map<std::string, std::string>& icons, const std::function<std::string(const std::string&)>& desktop,
        const std::function<bool(const std::string&)>& exists)
    {
        const auto configured = [&](const std::string& key) -> std::string {
            const auto found = icons.find(key);
            return found != icons.end() && exists(found->second) ? found->second : std::string{};
        };
        if (const std::string path = configured(id); !path.empty())
        {
            return path;
        }
        if (!file.empty() && exists(file))
        {
            return file;
        }
        if (id.starts_with('/') && exists(id))
        {
            return id;
        }
        if (!id.empty() && !id.starts_with('/'))
        {
            if (const std::string path = desktop(id); !path.empty())
            {
                return path;
            }
        }
        if (fallback.empty() || fallback == id)
        {
            return {};
        }
        if (const std::string path = configured(fallback); !path.empty())
        {
            return path;
        }
        return desktop(fallback);
    }

    std::string AppIconPath(const std::string& id, const std::string& file, const std::string& fallback,
        const std::map<std::string, std::string>& icons, GdkDisplay* display)
    {
        return ChooseAppIcon(
            id, file, fallback, icons,
            [display](const std::string& desktopId) {
                return display == nullptr || desktopId.empty() ? std::string{} : DesktopIconFile(desktopId, display);
            },
            [](const std::string& path) { return !path.empty() && g_file_test(path.c_str(), G_FILE_TEST_IS_REGULAR) != FALSE; });
    }
}
