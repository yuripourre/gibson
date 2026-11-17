#include "TextAtlas.h"

#include <gio/gio.h>
#include <pango/pangocairo.h>

#include <algorithm>

namespace Gibson
{
    namespace
    {
        constexpr const char* FontFamily = "Adwaita Sans, Cantarell, Sans";
        constexpr int AtlasWidth = 2048;
        constexpr int MaxAtlasHeight = 16384;
        constexpr int Padding = 4;

        PangoLayout* CreateLayout(PangoContext* context, const TextRequest& request)
        {
            PangoLayout* layout = pango_layout_new(context);
            PangoFontDescription* font = pango_font_description_from_string(FontFamily);
            pango_font_description_set_absolute_size(font, request.size * PANGO_SCALE);
            pango_font_description_set_weight(font, request.bold ? PANGO_WEIGHT_BOLD : PANGO_WEIGHT_MEDIUM);
            pango_layout_set_font_description(layout, font);
            pango_font_description_free(font);
            pango_layout_set_text(layout, request.text.c_str(), -1);
            pango_layout_set_single_paragraph_mode(layout, TRUE);
            if (request.maxWidth > 0)
            {
                pango_layout_set_width(layout, request.maxWidth * PANGO_SCALE);
                pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_MIDDLE);
            }
            return layout;
        }

        TextImage* Rasterize(const std::vector<TextRequest>& requests)
        {
            // Font maps are per thread, so this is safe off the main thread.
            // Each one holds the whole font set (a few MB), which is why every
            // atlas is drawn on the same thread.
            PangoFontMap* fontMap = pango_cairo_font_map_get_default();
            PangoContext* context = pango_font_map_create_context(fontMap);

            struct Placed
            {
                PangoLayout* layout;
                AtlasRect rect;
            };
            std::vector<Placed> placed;
            placed.reserve(requests.size());

            // Shelf packing: fill rows left to right.
            int x = 0, y = 0, rowHeight = 0;
            for (const auto& request : requests)
            {
                PangoLayout* layout = CreateLayout(context, request);
                int w, h;
                pango_layout_get_pixel_size(layout, &w, &h);
                w = std::min(AtlasWidth, std::max(1, w) + Padding * 2);
                h = std::max(1, h) + Padding * 2;
                if (x + w > AtlasWidth)
                {
                    x = 0;
                    y += rowHeight;
                    rowHeight = 0;
                }
                placed.push_back({layout, {x, y, w, h}});
                x += w;
                rowHeight = std::max(rowHeight, h);
            }

            auto* image = new TextImage;
            image->width = AtlasWidth;
            image->height = std::min(MaxAtlasHeight, std::max(4, (y + rowHeight + 3) / 4 * 4));

            // Drawn straight into the texture's pixels: an A8 row of the
            // atlas width is already 4-byte aligned, so cairo needs no padding.
            static_assert(AtlasWidth % 4 == 0);
            const int stride = cairo_format_stride_for_width(CAIRO_FORMAT_A8, image->width);
            image->pixels.assign(static_cast<size_t>(stride) * image->height, 0);
            cairo_surface_t* surface = cairo_image_surface_create_for_data(image->pixels.data(), CAIRO_FORMAT_A8, image->width, image->height, stride);
            cairo_t* cr = cairo_create(surface);
            cairo_set_source_rgba(cr, 0, 0, 0, 1);
            for (auto& item : placed)
            {
                cairo_move_to(cr, item.rect.x + Padding, item.rect.y + Padding);
                pango_cairo_update_layout(cr, item.layout);
                pango_cairo_show_layout(cr, item.layout);
                g_object_unref(item.layout);
                image->rects.push_back(item.rect);
            }
            cairo_destroy(cr);
            cairo_surface_flush(surface);
            cairo_surface_destroy(surface);
            g_object_unref(context);
            return image;
        }

        struct Job
        {
            std::vector<TextRequest> requests;
            std::function<void(std::shared_ptr<TextImage>)> done;
        };

        void RasterizeJob(gpointer data, gpointer)
        {
            GTask* task = G_TASK(data);
            auto* job = static_cast<Job*>(g_task_get_task_data(task));
            g_task_return_pointer(task, Rasterize(job->requests), [](gpointer image) { delete static_cast<TextImage*>(image); });
            g_object_unref(task);
        }

        // One thread of its own, kept for good, so there is one font map
        // besides GTK's rather than one per pool thread that ever drew text.
        GThreadPool* TextThread()
        {
            static GThreadPool* pool = g_thread_pool_new(RasterizeJob, nullptr, 1, TRUE, nullptr);
            return pool;
        }
    }

    void RasterizeText(std::vector<TextRequest> requests, std::function<void(std::shared_ptr<TextImage>)> done)
    {
        auto* job = new Job{std::move(requests), std::move(done)};
        GTask* task = g_task_new(nullptr, nullptr,
            [](GObject*, GAsyncResult* result, gpointer data) {
                auto* job = static_cast<Job*>(data);
                std::shared_ptr<TextImage> image{static_cast<TextImage*>(g_task_propagate_pointer(G_TASK(result), nullptr))};
                job->done(std::move(image));
                delete job;
            },
            job);
        g_task_set_task_data(task, job, nullptr);
        // The pool's thread takes this reference and returns the result
        // through the task, so `done` still runs on the caller's main context.
        g_thread_pool_push(TextThread(), task, nullptr);
    }
}
