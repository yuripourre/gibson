#include "HostFiles.h"

#include "Text.h"

#include <glib.h>

#ifdef _WIN32
#include "WinPort.h"
#else
#include <sys/statvfs.h>

#include <climits>
#include <cstdlib>
#endif

namespace Gibson
{
    std::string HostFiles::Read(const std::string& path) const
    {
        return ReadText(path);
    }

    std::vector<std::string> HostFiles::List(const std::string& folder) const
    {
        std::vector<std::string> names;
        g_autoptr(GDir) dir = g_dir_open(folder.c_str(), 0, nullptr);
        const char* name = nullptr;
        while (dir != nullptr && (name = g_dir_read_name(dir)) != nullptr)
        {
            names.emplace_back(name);
        }
        return names;
    }

    std::optional<DiskSpace> HostFiles::Space(const std::string& path) const
    {
        struct statvfs stats{};
        if (statvfs(path.c_str(), &stats) != 0 || stats.f_blocks == 0)
        {
            return std::nullopt;
        }
        const double block = static_cast<double>(stats.f_frsize);
        return DiskSpace{static_cast<double>(stats.f_blocks) * block, static_cast<double>(stats.f_blocks - stats.f_bfree) * block};
    }

    std::string HostFiles::Link(const std::string& path) const
    {
        g_autofree char* target = g_file_read_link(path.c_str(), nullptr);
        return target ? std::string(target) : std::string{};
    }

    std::string HostFiles::Resolve(const std::string& path) const
    {
#ifdef _WIN32
        g_autofree char* resolved = g_canonicalize_filename(path.c_str(), nullptr);
        return resolved ? std::string(resolved) : path;
#else
        char resolved[PATH_MAX];
        return realpath(path.c_str(), resolved) ? std::string(resolved) : path;
#endif
    }

    bool HostFiles::Exists(const std::string& path) const
    {
        return g_file_test(path.c_str(), G_FILE_TEST_EXISTS) != FALSE;
    }
}
