#include "ExePath.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <algorithm>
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
}
