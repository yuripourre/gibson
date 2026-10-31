#include "Thumbnails.h"

#include "Untrusted.h"

#include <gio/gdesktopappinfo.h>

namespace Gibson
{
    namespace
    {
        constexpr goffset MaxDirectImageSize = 8 * 1024 * 1024;
    }

    std::string ThumbnailFor(GFileInfo* info, GFile* file)
    {
        const char* thumb = g_file_info_get_attribute_byte_string(info, G_FILE_ATTRIBUTE_THUMBNAIL_PATH);
        if (thumb != nullptr && g_file_info_get_attribute_boolean(info, G_FILE_ATTRIBUTE_THUMBNAIL_IS_VALID))
        {
            return thumb;
        }
        g_autofree char* path = g_file_get_path(file);
        // What another computer sent is never opened here to be drawn: only
        // a thumbnail the system made (in its own sandbox) will do.
        if (path != nullptr && FromAnotherComputer(path))
        {
            return {};
        }
        if (g_file_info_get_size(info) <= MaxDirectImageSize)
        {
            return path ? path : "";
        }
        return {};
    }

    void FillAppIcon(Entry& entry, GFile* file)
    {
        g_autofree char* path = g_file_get_path(file);
        if (path == nullptr || FromAnotherComputer(path))
        {
            return;
        }
        g_autoptr(GDesktopAppInfo) app = g_desktop_app_info_new_from_filename(path);
        GIcon* icon = app ? g_app_info_get_icon(G_APP_INFO(app)) : nullptr;
        if (icon == nullptr)
        {
            return;
        }
        if (G_IS_FILE_ICON(icon))
        {
            g_autofree char* iconPath = g_file_get_path(g_file_icon_get_file(G_FILE_ICON(icon)));
            entry.thumb = iconPath ? iconPath : "";
            return;
        }
        g_autofree char* serialized = g_icon_to_string(icon);
        entry.icon = serialized ? serialized : "";
    }
}
