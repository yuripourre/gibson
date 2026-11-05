#include "DataPaths.h"

#include <glib.h>

#include <limits.h>
#include <unistd.h>

namespace Gibson
{
    namespace
    {
        std::string IfRegularFile(const char* path)
        {
            return path != nullptr && g_file_test(path, G_FILE_TEST_IS_REGULAR) ? std::string(path) : std::string();
        }

        std::string UnderGibsonShare(const char* base, const char* relativePath)
        {
            g_autofree char* path = g_build_filename(base, "gibson", relativePath, nullptr);
            return IfRegularFile(path);
        }
    }

    std::string ShareDataFile(const char* relativePath)
    {
        if (relativePath == nullptr || relativePath[0] == '\0')
        {
            return {};
        }
        for (const char* const* dir = g_get_system_data_dirs(); *dir != nullptr; ++dir)
        {
            if (const std::string found = UnderGibsonShare(*dir, relativePath); !found.empty())
            {
                return found;
            }
        }
        if (const std::string found = UnderGibsonShare(g_get_user_data_dir(), relativePath); !found.empty())
        {
            return found;
        }
        char exe[PATH_MAX];
        const ssize_t length = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
        if (length <= 0)
        {
            return {};
        }
        exe[length] = '\0';
        g_autofree char* binDir = g_path_get_dirname(exe);
        g_autofree char* installed = g_build_filename(binDir, "..", "share", "gibson", relativePath, nullptr);
        if (const std::string found = IfRegularFile(g_canonicalize_filename(installed, nullptr)); !found.empty())
        {
            return found;
        }
        g_autofree char* tree = g_build_filename(binDir, "..", "..", "data", relativePath, nullptr);
        return IfRegularFile(g_canonicalize_filename(tree, nullptr));
    }
}
