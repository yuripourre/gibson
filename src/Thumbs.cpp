#include "Thumbs.h"

#include <gdk-pixbuf/gdk-pixbuf.h>
#include <gio/gio.h>

#include <algorithm>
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
                g_autoptr(GdkPixbuf) loaded = gdk_pixbuf_new_from_file_at_scale(requests[i].path.c_str(), TileSize, TileSize, TRUE, nullptr);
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
