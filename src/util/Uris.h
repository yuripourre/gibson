#pragma once

#include <string>

namespace Gibson
{
    // The host to show for a web address ("www." dropped), or the address
    // itself when it has none.
    std::string HostOf(const std::string& url);

    // "example.com" → "https://example.com"; anything with a scheme stays.
    std::string NormalizeUrl(const std::string& text);

    // "~/x" → "<home>/x"; other paths stay.
    std::string ExpandHome(const std::string& path, const std::string& home);
    std::string ExpandHome(const std::string& path);
}
