#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace Gibson
{
    struct TextRequest
    {
        std::string text;
        float size{32};
        bool bold{false};
        // Wider text is ellipsized in the middle; 0 disables.
        int maxWidth{0};
    };

    struct AtlasRect
    {
        int x, y, w, h;
    };

    // Coverage-only (one byte per pixel) image; the shader tints it.
    struct TextImage
    {
        int width{};
        int height{};
        std::vector<uint8_t> pixels;
        std::vector<AtlasRect> rects;
    };

    // Lays out and draws the texts with Pango on a worker thread, packed into
    // one atlas. `done` runs on the main thread.
    void RasterizeText(std::vector<TextRequest> requests, std::function<void(std::shared_ptr<TextImage>)> done);
}
