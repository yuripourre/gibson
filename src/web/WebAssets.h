#pragma once

// The terminal page, compiled in (see embed.cmake).

#include <span>
#include <string_view>

namespace Gibson
{
    struct WebAsset
    {
        const char* name; // as served: "/", "/assets/app.js"
        const char* mime;
        const char* data;
        size_t size;
    };

    std::span<const WebAsset> WebAssets();
    const WebAsset* FindWebAsset(std::string_view path);
}
