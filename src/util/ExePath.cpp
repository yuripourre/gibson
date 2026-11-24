#include "ExePath.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <algorithm>
#elif defined(__APPLE__)
#include <glib.h>
#include <mach-o/dyld.h>

#include <climits>
#include <cstdint>
#include <cstdlib>
#include <vector>
#else
#include <climits>
#include <unistd.h>
#endif

namespace Gibson
{
    namespace
    {
#ifdef _WIN32
        // A path Windows handed us, as UTF-8.
        std::string FromWide(const std::wstring& text)
        {
            if (text.empty())
            {
                return {};
            }
            const int bytes = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
            std::string out(static_cast<size_t>(std::max(bytes, 0)), '\0');
            if (bytes > 0)
            {
                WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), bytes, nullptr, nullptr);
            }
            return out;
        }
#endif
    }

    std::string ExecutablePath()
    {
#ifdef _WIN32
        constexpr DWORD FirstGuess = 32768;
        std::wstring wide(FirstGuess, L'\0');
        const DWORD length = GetModuleFileNameW(nullptr, wide.data(), FirstGuess);
        if (length == 0 || length >= FirstGuess)
        {
            return {};
        }
        wide.resize(length);
        return FromWide(wide);
#elif defined(__APPLE__)
        // macOS has no /proc: dyld knows the path it was started by, which may hold symlinks.
        uint32_t size = 0;
        _NSGetExecutablePath(nullptr, &size);
        std::vector<char> exe(size + 1, '\0');
        if (size == 0 || _NSGetExecutablePath(exe.data(), &size) != 0)
        {
            return {};
        }
        char resolved[PATH_MAX];
        if (realpath(exe.data(), resolved) != nullptr)
        {
            return resolved;
        }
        return exe.data();
#else
        char exe[PATH_MAX];
        const ssize_t length = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
        if (length <= 0)
        {
            return {};
        }
        exe[length] = '\0';
        return exe;
#endif
    }

    void UseBundledGioModules()
    {
#ifdef __APPLE__
        if (g_getenv("GIO_MODULE_DIR") != nullptr)
        {
            return;
        }
        const std::string exe = ExecutablePath();
        const size_t slash = exe.rfind('/');
        if (slash == std::string::npos)
        {
            return;
        }
        const std::string modules = exe.substr(0, slash) + "/../lib/gibson/gio/modules";
        if (g_file_test(modules.c_str(), G_FILE_TEST_IS_DIR))
        {
            g_setenv("GIO_MODULE_DIR", modules.c_str(), TRUE);
        }
#endif
    }
}
