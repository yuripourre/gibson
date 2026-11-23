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
            // Format characters (zero-width spaces and joiners, marks, BOM) are
            // invisible: "Bob" with one is another string that looks like "Bob".
            return g_unichar_iscntrl(c) || g_unichar_type(c) == G_UNICODE_FORMAT || (c >= C1First && c <= C1Last) || (c >= BidiFirst && c <= BidiLast) ||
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

    bool ValidWindowsFileName(std::string_view name)
    {
        if (name.empty() || name.find_first_of("\\:*?\"<>|") != std::string_view::npos || name.back() == '.' || name.back() == ' ')
        {
            return false;
        }
        // The device names are reserved whatever follows the first dot.
        std::string stem{name.substr(0, name.find('.'))};
        while (!stem.empty() && stem.back() == ' ')
        {
            stem.pop_back();
        }
        for (char& c : stem)
        {
            c = static_cast<char>(g_ascii_toupper(c));
        }
        static const char* const devices[] = {"CON", "PRN", "AUX", "NUL", "CONIN$", "CONOUT$"};
        for (const char* device : devices)
        {
            if (stem == device)
            {
                return false;
            }
        }
        // COM1-9, LPT1-9, and their superscript forms (¹ ² ³).
        if (stem.size() >= 4 && (stem.rfind("COM", 0) == 0 || stem.rfind("LPT", 0) == 0))
        {
            const std::string rest = stem.substr(3);
            if ((rest.size() == 1 && rest[0] >= '0' && rest[0] <= '9') || rest == "\xC2\xB9" || rest == "\xC2\xB2" || rest == "\xC2\xB3")
            {
                return false;
            }
        }
        return true;
    }

    bool ValidFileName(std::string_view name)
    {
        if (name.empty() || name.size() > MaxNameBytes || name[0] == '.' || name.find('/') != std::string_view::npos ||
            name.find('\\') != std::string_view::npos || name.find('\0') != std::string_view::npos)
        {
            return false;
        }
#ifdef _WIN32
        if (!ValidWindowsFileName(name))
        {
            return false;
        }
#endif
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
