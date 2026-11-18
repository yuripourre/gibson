#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace Gibson
{
    struct ThumbRequest
    {
        int entry;
        std::string path;
    };

    struct ThumbImage
    {
        struct Tile
        {
            int entry;
            float u0, v0, u1, v1;
            // Width over height of the image inside the tile.
            float aspect;
        };

        int width{};
        int height{};
        std::vector<uint8_t> rgba;
        std::vector<Tile> tiles;
    };

    // Decodes and downscales images on a worker thread into one RGBA atlas.
    // Images that fail to load are skipped. `done` runs on the main thread.
    void LoadThumbnails(std::vector<ThumbRequest> requests, std::function<void(std::shared_ptr<ThumbImage>)> done);

    constexpr int MaxThumbnails = 64;

    // A program or a shortcut (.exe, .lnk), whose picture is its icon: on
    // Windows LoadThumbnails asks the shell for it.
    bool IsShellIconPath(const std::string& path);

    // How many windows can show a live picture at once.
    constexpr int MaxPreviews = 8;
    // The longest side of a window's picture, in pixels.
    constexpr int MaxPreviewPixels = 512;

    // Where in a captured buffer the window is.
    struct FrameCrop
    {
        int x{}, y{}, width{}, height{};
    };

    // A window's picture as RGBA, from the BGRA or BGRx rows of a captured
    // `width` x `height` buffer, averaged down by a whole factor to at most
    // `maxPixels` on its longest side. Null when the crop lies outside the
    // buffer or the buffer is too short for it.
    std::shared_ptr<ThumbImage> ScaleWindowFrame(const uint8_t* pixels, size_t size, int stride, int width, int height, FrameCrop crop, bool hasAlpha,
        int maxPixels = MaxPreviewPixels);
}
