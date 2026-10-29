#pragma once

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
}
