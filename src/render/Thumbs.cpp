#include "Thumbs.h"

#ifdef _WIN32
#include "win/ShellIcon.h"
#endif

#include <gdk-pixbuf/gdk-pixbuf.h>
#include <gio/gio.h>

#include <algorithm>
#include <cctype>
#include <cstring>

namespace Gibson
{
    namespace
    {
        constexpr int TileSize = 128;
        // A gap between tiles keeps mipmaps from bleeding neighbors together.
        constexpr int TileStride = TileSize + 4;
        constexpr int TilesPerRow = 8;

        ThumbImage* Load(const std::vector<ThumbRequest>& requests)
        {
            auto* image = new ThumbImage;
            const int count = std::min<int>(static_cast<int>(requests.size()), MaxThumbnails);
            const int rows = std::max(1, (count + TilesPerRow - 1) / TilesPerRow);
            image->width = TilesPerRow * TileStride;
            image->height = rows * TileStride;
            image->rgba.assign(static_cast<size_t>(image->width) * image->height * 4, 0);

            int slot = 0;
            for (int i = 0; i < count; ++i)
            {
#ifdef _WIN32
                g_autoptr(GdkPixbuf) loaded = IsShellIconPath(requests[i].path)
                    ? ShellIconPixbuf(requests[i].path, TileSize)
                    : gdk_pixbuf_new_from_file_at_scale(requests[i].path.c_str(), TileSize, TileSize, TRUE, nullptr);
#else
                g_autoptr(GdkPixbuf) loaded = gdk_pixbuf_new_from_file_at_scale(requests[i].path.c_str(), TileSize, TileSize, TRUE, nullptr);
#endif
                if (loaded == nullptr)
                {
                    continue;
                }
                g_autoptr(GdkPixbuf) pixbuf = gdk_pixbuf_add_alpha(loaded, FALSE, 0, 0, 0);
                const int w = gdk_pixbuf_get_width(pixbuf);
                const int h = gdk_pixbuf_get_height(pixbuf);
                const int stride = gdk_pixbuf_get_rowstride(pixbuf);
                const guchar* src = gdk_pixbuf_read_pixels(pixbuf);

                const int x0 = (slot % TilesPerRow) * TileStride;
                const int y0 = (slot / TilesPerRow) * TileStride;
                for (int row = 0; row < h; ++row)
                {
                    std::memcpy(&image->rgba[(static_cast<size_t>(y0 + row) * image->width + x0) * 4],
                        src + static_cast<size_t>(row) * stride, static_cast<size_t>(w) * 4);
                }

                image->tiles.push_back({requests[i].entry,
                    static_cast<float>(x0) / image->width, static_cast<float>(y0) / image->height,
                    static_cast<float>(x0 + w) / image->width, static_cast<float>(y0 + h) / image->height,
                    static_cast<float>(w) / h});
                ++slot;
            }
            return image;
        }

        struct Job
        {
            std::vector<ThumbRequest> requests;
            std::function<void(std::shared_ptr<ThumbImage>)> done;
        };
    }

    std::shared_ptr<ThumbImage> ScaleWindowFrame(const uint8_t* pixels, size_t size, int stride, int width, int height, FrameCrop crop, bool hasAlpha, int maxPixels)
    {
        if (pixels == nullptr || stride < width * 4 || crop.width <= 0 || crop.height <= 0 || crop.x < 0 || crop.y < 0 || crop.x + crop.width > width ||
            crop.y + crop.height > height)
        {
            return nullptr;
        }
        const size_t needed = static_cast<size_t>(crop.y + crop.height - 1) * stride + static_cast<size_t>(crop.x + crop.width) * 4;
        if (size < needed)
        {
            return nullptr;
        }
        const int longest = std::max(crop.width, crop.height);
        const int factor = std::max(1, (longest + maxPixels - 1) / std::max(1, maxPixels));
        auto image = std::make_shared<ThumbImage>();
        image->width = std::max(1, crop.width / factor);
        image->height = std::max(1, crop.height / factor);
        image->rgba.resize(static_cast<size_t>(image->width) * image->height * 4);
        const int across = std::min(factor, crop.width);
        const int down = std::min(factor, crop.height);
        const uint32_t samples = static_cast<uint32_t>(across) * down;
        uint8_t* out = image->rgba.data();
        for (int y = 0; y < image->height; ++y)
        {
            const uint8_t* row = pixels + static_cast<size_t>(crop.y + y * factor) * stride + static_cast<size_t>(crop.x) * 4;
            for (int x = 0; x < image->width; ++x)
            {
                uint32_t blue = 0, green = 0, red = 0, alpha = 0;
                for (int sy = 0; sy < down; ++sy)
                {
                    const uint8_t* source = row + static_cast<size_t>(sy) * stride + static_cast<size_t>(x * factor) * 4;
                    for (int sx = 0; sx < across; ++sx, source += 4)
                    {
                        blue += source[0];
                        green += source[1];
                        red += source[2];
                        alpha += source[3];
                    }
                }
                *out++ = static_cast<uint8_t>(red / samples);
                *out++ = static_cast<uint8_t>(green / samples);
                *out++ = static_cast<uint8_t>(blue / samples);
                *out++ = hasAlpha ? static_cast<uint8_t>(alpha / samples) : 255;
            }
        }
        return image;
    }

    bool IsShellIconPath(const std::string& path)
    {
        const size_t dot = path.find_last_of('.');
        if (dot == std::string::npos || path.find_first_of("\\/", dot) != std::string::npos)
        {
            return false;
        }
        std::string extension = path.substr(dot + 1);
        std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return extension == "exe" || extension == "lnk";
    }

    void LoadThumbnails(std::vector<ThumbRequest> requests, std::function<void(std::shared_ptr<ThumbImage>)> done)
    {
        auto* job = new Job{std::move(requests), std::move(done)};
        GTask* task = g_task_new(nullptr, nullptr,
            [](GObject*, GAsyncResult* result, gpointer data) {
                auto* job = static_cast<Job*>(data);
                std::shared_ptr<ThumbImage> image{static_cast<ThumbImage*>(g_task_propagate_pointer(G_TASK(result), nullptr))};
                job->done(std::move(image));
                delete job;
            },
            job);
        g_task_set_task_data(task, job, nullptr);
        g_task_run_in_thread(task, [](GTask* task, gpointer, gpointer data, GCancellable*) {
            auto* job = static_cast<Job*>(data);
            g_task_return_pointer(task, Load(job->requests), [](gpointer image) { delete static_cast<ThumbImage*>(image); });
        });
        g_object_unref(task);
    }
}
