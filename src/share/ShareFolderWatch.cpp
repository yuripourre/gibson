#include "ShareFolderWatch.h"

namespace Gibson
{
    ShareFolderWatch::~ShareFolderWatch()
    {
        if (m_timer != 0)
        {
            g_source_remove(m_timer);
        }
        if (m_monitor != nullptr)
        {
            g_file_monitor_cancel(m_monitor);
            g_object_unref(m_monitor);
        }
    }

    void ShareFolderWatch::Start(const std::string& folder)
    {
        g_autoptr(GFile) file = g_file_new_for_path(folder.c_str());
        m_monitor = g_file_monitor_directory(file, G_FILE_MONITOR_NONE, nullptr, nullptr);
        if (m_monitor == nullptr)
        {
            return;
        }
        g_signal_connect_swapped(m_monitor, "changed", G_CALLBACK(+[](ShareFolderWatch* self, GFile*, GFile*, GFileMonitorEvent) {
            if (self->m_timer == 0)
            {
                self->m_timer = g_timeout_add(GenerationDebounceMs, [](gpointer data) -> gboolean {
                    auto* watch = static_cast<ShareFolderWatch*>(data);
                    watch->m_timer = 0;
                    watch->Bump();
                    return G_SOURCE_REMOVE;
                }, self);
            }
        }), this);
    }

    void ShareFolderWatch::Bump()
    {
        const uint32_t generation = ++m_generation;
        if (m_bumped)
        {
            m_bumped(generation);
        }
    }
}
