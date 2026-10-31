#include "ShareFiles.h"

#include <gio/gio.h>

namespace Gibson
{
    std::string PathUri(const std::string& path)
    {
        g_autoptr(GFile) file = g_file_new_for_path(path.c_str());
        g_autofree char* uri = g_file_get_uri(file);
        return uri;
    }

    std::vector<std::string> FilePaths(const std::vector<std::string>& items)
    {
        std::vector<std::string> paths;
        for (const std::string& item : items)
        {
            g_autoptr(GFile) file = g_file_new_for_uri(item.c_str());
            if (g_autofree char* path = g_file_get_path(file))
            {
                paths.push_back(path);
            }
        }
        return paths;
    }

    std::string GuessMime(const std::string& name)
    {
        gboolean uncertain = FALSE;
        g_autofree char* type = g_content_type_guess(name.c_str(), nullptr, 0, &uncertain);
        g_autofree char* mime = type ? g_content_type_get_mime_type(type) : nullptr;
        return mime ? mime : "";
    }
}
