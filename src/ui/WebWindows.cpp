#include "WebWindows.h"

#include <gdk-pixbuf/gdk-pixbuf.h>

#include <algorithm>

namespace Gibson
{
    namespace
    {
        // Full size for most windows, so text is readable; JPEG keeps it light for a phone.
        constexpr int MaxPixels = 2000;
        constexpr const char* JpegQuality = "70";
        // A window nobody asked for in this long stops being captured.
        constexpr int64_t IdleMicroseconds = 5 * G_USEC_PER_SEC;
        constexpr guint TimerMs = 500;
    }

    WebWindows::WebWindows()
        : m_streams{[this](uint64_t id, std::shared_ptr<ThumbImage> image) { OnFrame(id, std::move(image)); }, [this](uint64_t id) { OnEnded(id); },
              MaxPixels}
    {
    }

    WebWindows::~WebWindows()
    {
        *m_alive = false;
        if (m_timer != 0)
        {
            g_source_remove(m_timer);
        }
        m_streams.SetWanted({});
    }

    gboolean WebWindows::OnTimer(gpointer data)
    {
        auto* self = static_cast<WebWindows*>(data);
        // Sync arms it again while anything is still being looked at.
        self->m_timer = 0;
        self->Sync();
        return G_SOURCE_REMOVE;
    }

    void WebWindows::SetWindows(const std::vector<OpenWindow>& windows)
    {
        {
            std::lock_guard lock{m_mutex};
            std::map<uint64_t, Entry> next;
            for (const OpenWindow& window : windows)
            {
                if (window.id == 0 || !IsTerminalApp(window.appId))
                {
                    continue;
                }
                Entry entry;
                const auto old = m_entries.find(window.id);
                if (old != m_entries.end())
                {
                    entry = std::move(old->second);
                }
                entry.info = {window.id, window.title, window.appId};
                next[window.id] = std::move(entry);
            }
            m_entries = std::move(next);
        }
        Sync();
    }

    std::vector<WebWindowInfo> WebWindows::Windows()
    {
        std::lock_guard lock{m_mutex};
        std::vector<WebWindowInfo> list;
        for (const auto& [id, entry] : m_entries)
        {
            list.push_back(entry.info);
        }
        return list;
    }

    void WebWindows::WakeSoon()
    {
        struct Wake
        {
            WebWindows* self;
            std::shared_ptr<std::atomic<bool>> alive;
        };
        g_idle_add(
            [](gpointer data) -> gboolean {
                std::unique_ptr<Wake> wake{static_cast<Wake*>(data)};
                if (*wake->alive)
                {
                    wake->self->Sync();
                }
                return G_SOURCE_REMOVE;
            },
            new Wake{this, m_alive});
    }

    std::optional<WebFrame> WebWindows::Frame(uint64_t id)
    {
        bool opened = false;
        std::optional<WebFrame> frame;
        {
            std::lock_guard lock{m_mutex};
            // Only terminals are ever offered: any other window's id is simply unknown.
            const auto found = m_entries.find(id);
            if (found == m_entries.end())
            {
                return std::nullopt;
            }
            const int64_t now = g_get_monotonic_time();
            // Newly opened (or opened again after a pause): capture it at once, not at the next tick.
            opened = found->second.lastAsked == 0 || now - found->second.lastAsked >= IdleMicroseconds;
            found->second.lastAsked = now;
            if (!found->second.jpeg.empty())
            {
                frame = WebFrame{found->second.seq, found->second.jpeg};
            }
        }
        if (opened)
        {
            WakeSoon();
        }
        return frame;
    }

    void WebWindows::Sync()
    {
        std::vector<uint64_t> wanted;
        {
            std::lock_guard lock{m_mutex};
            const int64_t now = g_get_monotonic_time();
            for (auto& [id, entry] : m_entries)
            {
                if (entry.lastAsked != 0 && now - entry.lastAsked < IdleMicroseconds)
                {
                    wanted.push_back(id);
                }
                else
                {
                    // Not looked at: its last picture would be stale, and is not kept.
                    entry.jpeg.clear();
                }
            }
        }
        m_streams.SetWanted(wanted);
        // The clock only runs while somebody is looking, to see them stop.
        if (wanted.empty() && m_timer != 0)
        {
            g_source_remove(m_timer);
            m_timer = 0;
        }
        else if (!wanted.empty() && m_timer == 0)
        {
            m_timer = g_timeout_add(TimerMs, &WebWindows::OnTimer, this);
        }
    }

    void WebWindows::OnFrame(uint64_t id, std::shared_ptr<ThumbImage> image)
    {
        if (!image || image->width <= 0 || image->height <= 0)
        {
            return;
        }
        GdkPixbuf* pixbuf = gdk_pixbuf_new_from_data(image->rgba.data(), GDK_COLORSPACE_RGB, TRUE, 8, image->width, image->height, image->width * 4,
            nullptr, nullptr);
        gchar* buffer = nullptr;
        gsize size = 0;
        const bool saved = pixbuf && gdk_pixbuf_save_to_buffer(pixbuf, &buffer, &size, "jpeg", nullptr, "quality", JpegQuality, nullptr);
        if (saved)
        {
            std::lock_guard lock{m_mutex};
            const auto found = m_entries.find(id);
            if (found != m_entries.end())
            {
                found->second.jpeg.assign(buffer, size);
                ++found->second.seq;
            }
        }
        g_free(buffer);
        if (pixbuf)
        {
            g_object_unref(pixbuf);
        }
    }

    void WebWindows::OnEnded(uint64_t id)
    {
        std::lock_guard lock{m_mutex};
        const auto found = m_entries.find(id);
        if (found != m_entries.end())
        {
            found->second.jpeg.clear();
        }
    }
}
