#include "LiveMarks.h"

#include "AppIcons.h"
#include "FrameLoop.h"
#include "Layout.h"
#include "Navigator.h"
#include "Sharing.h"

namespace Gibson
{
    namespace
    {
        constexpr gint64 LabelsPaceUs = 2 * G_USEC_PER_SEC;
    }

    LiveMarks::LiveMarks(AppContext& app)
        : m_app{app}
    {
    }

    LiveMarks::~LiveMarks()
    {
        StopCommandTimer();
        if (m_labelsTimer)
        {
            g_source_remove(m_labelsTimer);
        }
    }

    void LiveMarks::StopCommandTimer()
    {
        if (m_commandTimer)
        {
            g_source_remove(m_commandTimer);
            m_commandTimer = 0;
        }
    }

    void LiveMarks::UpdateMarks()
    {
        std::vector<CommandMark> marks;
        std::vector<LinkMark> links;
        if (m_app.navigator->InWorld() || m_app.scene.HasBrowsePad())
        {
            const auto& entries = m_app.scene.Entries();
            const Layout& layout = m_app.scene.GetLayout();
            const size_t padStart = m_app.scene.HasBrowsePad() ? m_app.scene.PadStart() : entries.size();
            for (const Item& item : layout.items)
            {
                if (static_cast<size_t>(item.index) >= padStart)
                {
                    continue;
                }
                const Entry& entry = entries[static_cast<size_t>(item.index)];
                if (m_app.formats.Runs(entry))
                {
                    marks.push_back({entry.id, item.x, item.z});
                }
                if (entry.symlinkTarget.empty() || entry.missing)
                {
                    continue;
                }
                // Resolve where the link points to find the target's object, if placed.
                g_autoptr(GFile) link = g_file_new_for_uri(entry.uri.c_str());
                g_autoptr(GFile) parent = g_file_get_parent(link);
                g_autoptr(GFile) target = g_path_is_absolute(entry.symlinkTarget.c_str()) || !parent
                    ? g_file_new_for_path(entry.symlinkTarget.c_str())
                    : g_file_resolve_relative_path(parent, entry.symlinkTarget.c_str());
                g_autofree char* targetUri = g_file_get_uri(target);
                const int targetIndex = m_app.scene.IndexOf(targetUri);
                if (targetIndex >= 0 && static_cast<size_t>(targetIndex) < padStart)
                {
                    const Item* to = LayoutItemFor(layout, targetIndex);
                    if (to != nullptr)
                    {
                        links.push_back({item.x, item.z, to->x, to->z});
                    }
                }
            }
        }
        m_app.landscape.SetCommands(std::move(marks), m_app.commands, m_app.frames->Clock());
        m_app.landscape.SetLinks(std::move(links));
        m_app.frames->Ambient();
    }

    void LiveMarks::SyncLandLabels()
    {
        const std::string key = m_app.landscape.LabelsKey();
        if (key == m_landKeyRequested || !m_app.realized)
        {
            return;
        }
        // The first change shows at once; those right behind it wait their turn.
        const gint64 now = g_get_monotonic_time();
        if (now < m_labelsAllowedAt)
        {
            if (!m_labelsTimer)
            {
                m_labelsTimer = g_timeout_add(static_cast<guint>((m_labelsAllowedAt - now) / 1000) + 1, [](gpointer data) -> gboolean {
                    auto* self = static_cast<LiveMarks*>(data);
                    self->m_labelsTimer = 0;
                    self->SyncLandLabels();
                    return G_SOURCE_REMOVE;
                }, this);
            }
            return;
        }
        m_labelsAllowedAt = now + LabelsPaceUs;
        m_landKeyRequested = key;
        RasterizeText(m_app.landscape.LabelRequests(), [this, key](std::shared_ptr<TextImage> image) {
            // A newer set of labels may be on its way; this one is stale then.
            if (image && key == m_app.landscape.LabelsKey())
            {
                m_app.landscape.SetLabelRects(*image, key, m_app.renderer);
                m_app.renderer.SetLandAtlas(std::move(image));
                m_app.frames->Invalidate();
            }
        });
    }

    void LiveMarks::SyncLandIcons()
    {
        const std::string key = m_app.landscape.IconsKey();
        if (key == m_iconsKeyRequested || !m_app.realized)
        {
            return;
        }
        m_iconsKeyRequested = key;
        std::vector<ThumbRequest> requests;
        const std::vector<std::string> ids = m_app.landscape.AppIcons();
        const LandGeometry& geometry = m_app.landscape.Geometry();
        GdkDisplay* display = gtk_widget_get_display(m_app.window->Area());
        for (size_t i = 0; i < ids.size(); ++i)
        {
            std::string file;
            std::string fallback;
            for (const LandIcon& icon : geometry.icons)
            {
                if (icon.appId == ids[i])
                {
                    file = icon.file;
                    fallback = icon.fallback;
                    break;
                }
            }
            const std::string path = AppIconPath(ids[i], file, fallback, m_app.config.icons, display);
            if (!path.empty())
            {
                requests.push_back({static_cast<int>(i), path});
            }
        }
        if (requests.empty())
        {
            return;
        }
        LoadThumbnails(std::move(requests), [this, key](std::shared_ptr<ThumbImage> image) {
            // The apps may have changed meanwhile, which would shift the tiles' entries.
            if (image && key == m_app.landscape.IconsKey())
            {
                m_app.landscape.SetIconTiles(*image, m_app.renderer);
                m_app.renderer.SetLandIconAtlas(std::move(image));
                m_app.frames->Invalidate();
            }
        });
    }

    // Commands are sampled once a second, and only while one is active.
    void LiveMarks::CommandTimer()
    {
        if (m_app.paused || m_commandTimer || !m_app.commands.AnyActive())
        {
            return;
        }
        m_commandTimer = g_timeout_add_seconds(1, [](gpointer data) -> gboolean {
            auto* self = static_cast<LiveMarks*>(data);
            self->m_app.commands.Sample();
            // Uptime ticks in the status line even when nothing else changed.
            self->UpdateMarks();
            if (!self->m_app.commands.AnyActive() || self->m_app.paused)
            {
                self->m_commandTimer = 0;
                return G_SOURCE_REMOVE;
            }
            return G_SOURCE_CONTINUE;
        }, this);
    }

    void LiveMarks::ApplyRunning()
    {
        if (m_app.config.telemetry)
        {
            // Another computer watching ours keeps it measuring while covered.
            m_app.monitor.SetRunning(!m_app.paused || (m_app.sharing && m_app.sharing->Watched()));
        }
    }
}
