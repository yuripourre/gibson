#include "Uris.h"

#include <glib.h>

namespace Gibson
{
    std::string HostOf(const std::string& url)
    {
        g_autoptr(GUri) uri = g_uri_parse(url.c_str(), G_URI_FLAGS_NONE, nullptr);
        const char* host = uri ? g_uri_get_host(uri) : nullptr;
        if (host == nullptr || host[0] == '\0')
        {
            return url;
        }
        return g_str_has_prefix(host, "www.") ? host + 4 : host;
    }

    std::string NormalizeUrl(const std::string& text)
    {
        return text.find("://") == std::string::npos && !g_str_has_prefix(text.c_str(), "mailto:") ? "https://" + text : text;
    }

    std::string ExpandHome(const std::string& path, const std::string& home)
    {
        if (path.empty() || path[0] != '~')
        {
            return path;
        }
        g_autofree char* expanded = g_build_filename(home.c_str(), path.c_str() + 1, nullptr);
        return expanded;
    }

    std::string ExpandHome(const std::string& path)
    {
        return ExpandHome(path, g_get_home_dir());
    }
}
