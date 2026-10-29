#pragma once

#include "Entry.h"
#include "FormatRegistry.h"

#include <gio/gio.h>

#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace Gibson
{

    struct Listing
    {
        std::string uri;
        std::string name;
        std::vector<Entry> entries;
        bool truncated{};
    };

    // File system operations on top of Gio. Callbacks run on the main thread
    // with an empty error string on success.
    class FsService
    {
    public:
        using Done = std::function<void(const std::string& error)>;
        using Listed = std::function<void(std::shared_ptr<Listing> listing, const std::string& error)>;

        // Entries get their format from `formats`, which must outlive the service.
        explicit FsService(const FormatRegistry& formats)
            : m_formats{formats}
        {
        }
        ~FsService();

        // Runs on a worker thread.
        void List(const std::string& uri, bool showHidden, int maxItems, Listed done);
        // Looks up each uri on a worker thread; entries come back in the same
        // order, with `missing` set for those that no longer exist.
        void Stat(std::vector<std::string> uris, std::function<void(std::vector<Entry> entries)> done);

        void Open(const std::string& uri, GAppLaunchContext* context, Done done);
        void Trash(const std::string& uri, Done done);
        void Rename(const std::string& uri, const std::string& name, Done done);
        void MakeDirectory(const std::string& parentUri, const std::string& name, Done done);
        // Asks the file manager (org.freedesktop.FileManager1) to show the item,
        // or to open it when it is a folder and `openFolder` is set.
        void ShowInFileManager(const std::string& uri, bool openFolder, Done done);

        // Watches one directory at a time; `changed` fires (debounced) after
        // entries are added, removed or renamed.
        void Watch(const std::string& uri, std::function<void(const std::string& uri)> changed);
        void Unwatch();

    private:
        static void OnMonitorChanged(GFileMonitor* monitor, GFile* file, GFile* other, GFileMonitorEvent event, gpointer data);
        static gboolean OnDebounce(gpointer data);

        const FormatRegistry& m_formats;
        GFileMonitor* m_monitor{};
        std::string m_watchedUri;
        std::function<void(const std::string&)> m_changed;
        guint m_debounce{};
    };
}
