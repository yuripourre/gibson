#pragma once

// A Windows command line from separate arguments, quoted the way
// CommandLineToArgvW and the C runtime split it again. Header only and free of
// Win32, so the small supervisor (gibson-supervisor) uses it without GLib, and the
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

    // `text` as a PowerShell single-quoted string, where nothing is expanded. PowerShell
    // ends such a string at any of its four single quotes (' and U+2018 to U+201B, which a
    // computer's name may well hold), and doubling one keeps it: each is doubled.
    inline std::string QuotePowerShell(const std::string& text)
    {
        std::string out = "'";
        for (size_t i = 0; i < text.size(); ++i)
        {
            const char c = text[i];
            out += c;
            if (c == '\'')
            {
                out += c;
            }
            // U+2018..U+201B in UTF-8: E2 80 98..9B.
            else if (static_cast<unsigned char>(c) == 0xE2 && i + 2 < text.size() && static_cast<unsigned char>(text[i + 1]) == 0x80 &&
                     static_cast<unsigned char>(text[i + 2]) >= 0x98 && static_cast<unsigned char>(text[i + 2]) <= 0x9B)
            {
                out += text.substr(i + 1, 2);
                out += text.substr(i, 3);
                i += 2;
            }
        }
        return out + "'";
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
