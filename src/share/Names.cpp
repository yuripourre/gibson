#include "Names.h"

#include <glib.h>

namespace Gibson
{
    namespace
    {
        constexpr gunichar BidiFirst = 0x202A;
        constexpr gunichar BidiLast = 0x202E;
        constexpr gunichar IsolateFirst = 0x2066;
        constexpr gunichar IsolateLast = 0x2069;
        constexpr gunichar C1First = 0x80;
        constexpr gunichar C1Last = 0x9F;
        constexpr gunichar LineSeparator = 0x2028;
        constexpr gunichar ParagraphSeparator = 0x2029;

        bool Forbidden(gunichar c)
        {
            return g_unichar_iscntrl(c) || (c >= C1First && c <= C1Last) || (c >= BidiFirst && c <= BidiLast) ||
                   (c >= IsolateFirst && c <= IsolateLast) || c == LineSeparator || c == ParagraphSeparator;
        }
    }

    std::string SanitizeText(std::string_view text, size_t maxBytes)
    {
        std::string out;
        const char* p = text.data();
        const char* end = p + text.size();
        while (p < end)
        {
            const gunichar c = g_utf8_get_char_validated(p, end - p);
            if (c == static_cast<gunichar>(-1) || c == static_cast<gunichar>(-2))
            {
                // Not UTF-8: skip the byte.
                ++p;
                continue;
            }
            const char* next = g_utf8_next_char(p);
            if (!Forbidden(c))
            {
                if (out.size() + static_cast<size_t>(next - p) > maxBytes)
                {
                    break;
                }
                out.append(p, static_cast<size_t>(next - p));
            }
            p = next;
        }
        return out.empty() ? "?" : out;
    }

    bool ValidFileName(std::string_view name)
    {
        if (name.empty() || name.size() > MaxNameBytes || name[0] == '.' || name.find('/') != std::string_view::npos ||
            name.find('\0') != std::string_view::npos)
        {
            return false;
        }
        if (!g_utf8_validate(name.data(), static_cast<gssize>(name.size()), nullptr))
        {
            return false;
        }
        const char* p = name.data();
        const char* end = p + name.size();
        while (p < end)
        {
            if (Forbidden(g_utf8_get_char(p)))
            {
                return false;
            }
            p = g_utf8_next_char(p);
        }
        return true;
    }

    bool ValidRelativePath(std::string_view path)
    {
        if (path.empty())
        {
            return true;
        }
        size_t start = 0;
        while (start <= path.size())
        {
            const size_t slash = path.find('/', start);
            const std::string_view part = path.substr(start, slash == std::string_view::npos ? std::string_view::npos : slash - start);
            if (!ValidFileName(part))
            {
                return false;
            }
            if (slash == std::string_view::npos)
            {
                break;
            }
            start = slash + 1;
        }
        return true;
    }
}
