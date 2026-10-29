#include "FolderWatcher.h"

namespace Gibson
{
    namespace
    {
        constexpr guint DebounceMs = 150;
    }

    FolderWatcher::~FolderWatcher()
    {
        if (m_debounce)
        {
            g_source_remove(m_debounce);
        }
        g_clear_object(&m_monitor);
    }

    void FolderWatcher::Watch(const std::string& uri, std::function<void(const std::string& uri)> changed)
    {
        m_changed = std::move(changed);
        if (uri == m_watchedUri && m_monitor)
        {
            return;
        }

        g_clear_object(&m_monitor);
        m_watchedUri = uri;
        g_autoptr(GFile) directory = g_file_new_for_uri(uri.c_str());
        m_monitor = g_file_monitor_directory(directory, G_FILE_MONITOR_WATCH_MOVES, nullptr, nullptr);
        if (m_monitor)
        {
            g_signal_connect(m_monitor, "changed", G_CALLBACK(&FolderWatcher::OnMonitorChanged), this);
        }
    }

    void FolderWatcher::Unwatch()
    {
        if (m_debounce)
        {
            g_source_remove(m_debounce);
            m_debounce = 0;
        }
        g_clear_object(&m_monitor);
        m_watchedUri.clear();
        m_changed = nullptr;
    }

    void FolderWatcher::OnMonitorChanged(GFileMonitor*, GFile*, GFile*, GFileMonitorEvent event, gpointer data)
    {
        auto* self = static_cast<FolderWatcher*>(data);
        switch (event)
        {
            case G_FILE_MONITOR_EVENT_CREATED:
            case G_FILE_MONITOR_EVENT_DELETED:
            case G_FILE_MONITOR_EVENT_MOVED_IN:
            case G_FILE_MONITOR_EVENT_MOVED_OUT:
            case G_FILE_MONITOR_EVENT_RENAMED:
            case G_FILE_MONITOR_EVENT_CHANGES_DONE_HINT:
                break;
            default:
                return;
        }
        if (self->m_debounce)
        {
            g_source_remove(self->m_debounce);
        }
        self->m_debounce = g_timeout_add(DebounceMs, &FolderWatcher::OnDebounce, self);
    }

    gboolean FolderWatcher::OnDebounce(gpointer data)
    {
        auto* self = static_cast<FolderWatcher*>(data);
        self->m_debounce = 0;
        if (self->m_changed)
        {
            self->m_changed(self->m_watchedUri);
        }
        return G_SOURCE_REMOVE;
    }
}
