#include "Untrusted.h"

#include "Peer.h"

#include <glib.h>
#include <sys/xattr.h>

namespace Gibson
{
    bool FromAnotherComputer(const std::string& path)
    {
        if (path.empty())
        {
            return false;
        }
        if (getxattr(path.c_str(), FromAttribute, nullptr, 0) >= 0)
        {
            return true;
        }
        g_autofree char* fetched = g_build_filename(g_get_user_cache_dir(), FetchedFolder, nullptr);
        const std::string fetchedPrefix = std::string(fetched) + "/";
        if (path.compare(0, fetchedPrefix.size(), fetchedPrefix) == 0)
        {
            return true;
        }
        return path.find(std::string("/") + ReceivedFolder + "/") != std::string::npos;
    }
}
