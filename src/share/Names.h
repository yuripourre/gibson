#pragma once

// Names that come from another machine: what is safe to show and to create.

#include <string>
#include <string_view>

namespace Gibson
{
    constexpr size_t MaxNameBytes = 255;
    constexpr size_t MaxPeerNameBytes = 64;

    // Valid UTF-8 without control characters, bidi overrides or isolates, cut
    // to `maxBytes` at a character boundary; "?" when nothing is left.
    std::string SanitizeText(std::string_view text, size_t maxBytes);

    // A single file name that may be created: not empty, not . or .., no
    // slash, NUL or control characters, no leading dot, valid UTF-8, at most
    // MaxNameBytes.
    bool ValidFileName(std::string_view name);
    // What Windows adds to that: no `\` (a folder there), `:` (a drive or a hidden
    // data stream), `*?"<>|`, trailing dot or space (dropped, so two names meet),
    // or a device name (CON, NUL, COM1…, with any extension). ValidFileName asks
    // it on Windows; `\` is refused everywhere.
    bool ValidWindowsFileName(std::string_view name);

    // A relative path of valid names joined by "/" (empty is the root).
    bool ValidRelativePath(std::string_view path);

    // `name`, or "stem (2).ext", "stem (3).ext"... for the first one `taken` refuses.
    template <typename Taken>
    std::string UniqueName(const std::string& name, Taken&& taken)
    {
        if (!taken(name))
        {
            return name;
        }
        const size_t dot = name.rfind('.');
        const bool hasExtension = dot != std::string::npos && dot > 0;
        const std::string stem = hasExtension ? name.substr(0, dot) : name;
        const std::string extension = hasExtension ? name.substr(dot) : std::string{};
        for (int n = 2;; ++n)
        {
            std::string candidate = stem + " (" + std::to_string(n) + ")" + extension;
            if (!taken(candidate))
            {
                return candidate;
            }
        }
    }
}
