#include "ShareSetup.h"

#include "LocalApi.h"

#include <glib.h>
#include <glib/gstdio.h>

#include <fcntl.h>
#include <unistd.h>
#ifdef _WIN32
#include "WinPort.h"
#include <io.h>
#else
#include <sys/file.h>
#endif

namespace Gibson
{
    namespace
    {
        constexpr const char* TestModeVariable = "GIBSON_SHARE_TEST";
        constexpr const char* AppFolder = "gibson";
        constexpr const char* LockFile = "share.lock";
        constexpr int PrivateFolderMode = 0700;
        constexpr int PrivateFileMode = 0600;

        std::string UserPath(const char* base, const char* tail)
        {
            g_autofree char* path = g_build_filename(base, AppFolder, tail, nullptr);
            return path;
        }
    }

    bool ShareLock::Take(const std::string& dataFolder)
    {
        Release();
        g_mkdir_with_parents(dataFolder.c_str(), PrivateFolderMode);
        g_autofree char* path = g_build_filename(dataFolder.c_str(), LockFile, nullptr);
        const int fd = open(path, O_RDWR | O_CREAT | O_CLOEXEC, PrivateFileMode);
        if (fd < 0)
        {
            return false;
        }
#ifdef _WIN32
        OVERLAPPED overlapped{};
        const HANDLE handle = reinterpret_cast<HANDLE>(_get_osfhandle(fd));
        const bool locked = handle != INVALID_HANDLE_VALUE &&
            LockFileEx(handle, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &overlapped);
        if (!locked)
#else
        if (flock(fd, LOCK_EX | LOCK_NB) != 0)
#endif
        {
            close(fd);
            return false;
        }
        m_fd = fd;
        return true;
    }

    void ShareLock::Release()
    {
        if (m_fd >= 0)
        {
            close(m_fd);
            m_fd = -1;
        }
    }

    ShareSettings DefaultShareSettings()
    {
        ShareSettings settings;
        g_autofree char* dataFolder = g_build_filename(g_get_user_data_dir(), AppFolder, nullptr);
        settings.dataFolder = dataFolder;
        settings.peersFile = UserPath(g_get_user_config_dir(), "peers.ini");
        settings.cacheFolder = UserPath(g_get_user_cache_dir(), "share");
        settings.testMode = g_getenv(TestModeVariable) != nullptr;
        settings.updateFolder = UserPath(g_get_user_data_dir(), "update");
        settings.genFolder = UserPath(g_get_user_cache_dir(), "gen");
        settings.genJobsFolder = UserPath(g_get_user_cache_dir(), "jobs");
        settings.apiSocket = ApiSocketPath();
        settings.shareSocket = ShareSocketPath();
        return settings;
    }
}
