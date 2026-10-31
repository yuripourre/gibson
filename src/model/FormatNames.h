#pragma once

// The names of the formats other packages refer to directly. Every other
// format is found only by matching.

#include <string_view>

namespace Gibson::FormatNames
{
    constexpr std::string_view Other = "other";
    constexpr std::string_view Folder = "folder";
    constexpr std::string_view Link = "link";
    constexpr std::string_view Command = "command";
    constexpr std::string_view Unassigned = "unassigned";
    constexpr std::string_view Gateway = "gateway";
}
