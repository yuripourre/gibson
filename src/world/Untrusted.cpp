#include "Untrusted.h"

#include "Peer.h"

#include <glib.h>
#ifndef _WIN32
#include <sys/xattr.h>
#else
#include "WinPort.h"
#endif

namespace Gibson
{
    bool FromAnotherComputer(const std::string& path)
    {
        if (path.empty())
        {
            return false;
        }
#ifdef _WIN32
        const HANDLE stream = CreateFileW((Widen(path) + L":gibson.from").c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
            OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (stream != INVALID_HANDLE_VALUE)
        {
            CloseHandle(stream);
            return true;
        }
#else
        if (getxattr(path.c_str(), FromAttribute, nullptr, 0) >= 0)
        {
            return true;
        }
#endif
        g_autofree char* fetched = g_build_filename(g_get_user_cache_dir(), FetchedFolder, nullptr);
        const std::string fetchedPrefix = std::string(fetched) + "/";
        if (path.compare(0, fetchedPrefix.size(), fetchedPrefix) == 0)
        {
            return true;
        }
        if (path.find(std::string("/") + ReceivedFolder + "/") != std::string::npos)
        {
            return true;
        }
        return path.find(std::string("\\") + ReceivedFolder + "\\") != std::string::npos;
    }
}
