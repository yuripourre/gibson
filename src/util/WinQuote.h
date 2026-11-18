#pragma once

// A Windows command line from separate arguments, quoted the way
// CommandLineToArgvW and the C runtime split it again. Header only and free of
// Win32, so the small supervisor (gibson-desktop) uses it without GLib, and the
// tests run it anywhere.

#include <string>
#include <vector>

namespace Gibson
{
    inline std::wstring QuoteWinArg(const std::wstring& arg)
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

    inline std::wstring JoinWinArgs(const std::vector<std::wstring>& args)
    {
        std::wstring line;
        for (const std::wstring& arg : args)
        {
            if (!line.empty())
            {
                line += L' ';
            }
            line += QuoteWinArg(arg);
        }
        return line;
    }
}
