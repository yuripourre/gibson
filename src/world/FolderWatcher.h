#pragma once

#include <gio/gio.h>

#include <functional>
#include <string>

namespace Gibson
{
    // Watches one folder at a time; `changed` fires on the main thread, once
    // things settle (150 ms), after entries are added, removed or renamed.
    class FolderWatcher
    {
    public:
        FolderWatcher() = default;
        ~FolderWatcher();
        FolderWatcher(const FolderWatcher&) = delete;
        FolderWatcher& operator=(const FolderWatcher&) = delete;

        void Watch(const std::string& uri, std::function<void(const std::string& uri)> changed);
        void Unwatch();

    private:
        static void OnMonitorChanged(GFileMonitor* monitor, GFile* file, GFile* other, GFileMonitorEvent event, gpointer data);
        static gboolean OnDebounce(gpointer data);

        GFileMonitor* m_monitor{};
        std::string m_watchedUri;
        std::function<void(const std::string&)> m_changed;
        guint m_debounce{};
    };
}
