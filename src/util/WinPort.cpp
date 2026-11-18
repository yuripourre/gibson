#include "WinPort.h"

#ifdef _WIN32

#include <glib.h>

#include <tlhelp32.h>

#include <algorithm>
#include <cerrno>
#include <vector>

namespace
{
    int Walk(const std::string& path, int (*fn)(const char*, const struct stat*, int, struct FTW*), int level)
    {
        const DWORD attrs = GetFileAttributesW(Widen(path).c_str());
        if (attrs == INVALID_FILE_ATTRIBUTES)
        {
            return 0;
        }
        struct stat info{};
        const bool link = (attrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
        if (!link && stat(path.c_str(), &info) != 0)
        {
            return 0;
        }
        FTW state{};
        state.level = level;
        if (link)
        {
            return fn(path.c_str(), &info, FTW_SL, &state);
        }
        if ((attrs & FILE_ATTRIBUTE_DIRECTORY) == 0)
        {
            return fn(path.c_str(), &info, FTW_F, &state);
        }
        std::string pattern = path;
        if (!pattern.empty() && pattern.back() != '\\' && pattern.back() != '/')
        {
            pattern += '\\';
        }
        const std::wstring search = Widen(pattern + "*");
        WIN32_FIND_DATAW found{};
        const HANDLE listing = FindFirstFileW(search.c_str(), &found);
        if (listing != INVALID_HANDLE_VALUE)
        {
            do
            {
                const std::wstring name = found.cFileName;
                if (name == L"." || name == L"..")
                {
                    continue;
                }
                const int walked = Walk(pattern + Narrow(name), fn, level + 1);
                if (walked != 0)
                {
                    FindClose(listing);
                    return walked;
                }
            } while (FindNextFileW(listing, &found));
            FindClose(listing);
        }
        return fn(path.c_str(), &info, FTW_DP, &state);
    }
}

int nftw(const char* path, int (*fn)(const char*, const struct stat*, int, struct FTW*), int, int)
{
    if (path == nullptr || fn == nullptr)
    {
        return -1;
    }
    return Walk(path, fn, 0);
}

int statvfs(const char* path, struct statvfs* out)
{
    if (path == nullptr || out == nullptr)
    {
        return -1;
    }
    ULARGE_INTEGER available{};
    ULARGE_INTEGER total{};
    ULARGE_INTEGER free{};
    if (!GetDiskFreeSpaceExW(Widen(path).c_str(), &available, &total, &free))
    {
        return -1;
    }
    out->f_frsize = 1;
    out->f_bavail = available.QuadPart;
    out->f_blocks = total.QuadPart;
    out->f_bfree = free.QuadPart;
    return 0;
}

int lstat(const char* path, struct stat* out)
{
    if (path == nullptr || out == nullptr)
    {
        errno = EINVAL;
        return -1;
    }
    const DWORD attrs = GetFileAttributesW(Widen(path).c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES)
    {
        errno = ENOENT;
        return -1;
    }
    if ((attrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0)
    {
        *out = {};
        return 0;
    }
    return stat(path, out);
}

std::wstring Widen(const std::string& text)
    {
        if (text.empty())
        {
            return {};
        }
        const int chars = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
        std::wstring out(static_cast<size_t>(std::max(chars, 0)), L'\0');
        if (chars > 0)
        {
            MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), chars);
        }
        return out;
    }

    std::string Narrow(const std::wstring& text)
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

namespace
{
    std::wstring QuoteArg(const std::wstring& arg)
    {
        if (arg.empty())
        {
            return L"\"\"";
        }
        if (arg.find_first_of(L" \t\"") == std::wstring::npos)
        {
            return arg;
        }
        std::wstring quoted = L"\"";
        unsigned slashes = 0;
        for (const wchar_t c : arg)
        {
            if (c == L'\\')
            {
                ++slashes;
                continue;
            }
            if (c == L'"')
            {
                quoted.append(slashes * 2 + 1, L'\\');
                slashes = 0;
            }
            else
            {
                quoted.append(slashes, L'\\');
                slashes = 0;
            }
            quoted += c;
        }
        quoted.append(slashes * 2, L'\\');
        quoted += L'"';
        return quoted;
    }

    void KillOne(DWORD pid)
    {
        const HANDLE process = OpenProcess(PROCESS_TERMINATE, FALSE, pid);
        if (process != nullptr)
        {
            TerminateProcess(process, 1);
            CloseHandle(process);
        }
    }
}

void KillProcessTree(unsigned long pid)
{
    std::vector<DWORD> children;
    const HANDLE listing = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (listing != INVALID_HANDLE_VALUE)
    {
        PROCESSENTRY32W entry{};
        entry.dwSize = sizeof(entry);
        for (BOOL more = Process32FirstW(listing, &entry); more; more = Process32NextW(listing, &entry))
        {
            if (entry.th32ParentProcessID == pid && entry.th32ProcessID != pid)
            {
                children.push_back(entry.th32ProcessID);
            }
        }
        CloseHandle(listing);
    }
    for (const DWORD child : children)
    {
        KillProcessTree(child);
    }
    KillOne(static_cast<DWORD>(pid));
}

std::wstring CommandLine(const std::vector<std::string>& args)
{
    std::wstring line;
    for (const std::string& arg : args)
    {
        if (!line.empty())
        {
            line += L' ';
        }
        line += QuoteArg(Widen(arg));
    }
    return line;
}

#endif
