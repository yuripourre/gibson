#include "FsService.h"

#include <gio/gdesktopappinfo.h>

#include <array>
#include <string_view>

namespace Gibson
{
    namespace
    {
        constexpr guint DebounceMs = 150;
        // Folder "fullness" only needs a rough figure.
        constexpr int MaxChildCount = 100;
        // Images without a cached thumbnail are decoded from the file itself
        // when they are small enough to do so quickly.
        constexpr goffset MaxDirectImageSize = 8 * 1024 * 1024;

        constexpr const char* ListAttributes =
            G_FILE_ATTRIBUTE_STANDARD_NAME ","
            G_FILE_ATTRIBUTE_STANDARD_DISPLAY_NAME ","
            G_FILE_ATTRIBUTE_STANDARD_TYPE ","
            G_FILE_ATTRIBUTE_STANDARD_SIZE ","
            G_FILE_ATTRIBUTE_STANDARD_CONTENT_TYPE ","
            G_FILE_ATTRIBUTE_STANDARD_IS_HIDDEN ","
            G_FILE_ATTRIBUTE_STANDARD_IS_BACKUP ","
            G_FILE_ATTRIBUTE_TIME_MODIFIED ","
            G_FILE_ATTRIBUTE_THUMBNAIL_PATH ","
            G_FILE_ATTRIBUTE_THUMBNAIL_IS_VALID ","
            G_FILE_ATTRIBUTE_STANDARD_IS_SYMLINK ","
            G_FILE_ATTRIBUTE_STANDARD_SYMLINK_TARGET;

        bool StartsWith(std::string_view text, std::string_view prefix)
        {
            return text.substr(0, prefix.size()) == prefix;
        }

        bool OneOf(std::string_view text, std::initializer_list<std::string_view> options)
        {
            for (auto option : options)
            {
                if (text == option)
                {
                    return true;
                }
            }
            return false;
        }

        std::string MimeType(GFileInfo* info)
        {
            const char* raw = g_file_info_get_content_type(info);
            g_autofree char* mime = raw ? g_content_type_get_mime_type(raw) : nullptr;
            return mime ? mime : "";
        }

        Kind KindOf(GFileInfo* info, std::string_view type)
        {
            if (g_file_info_get_file_type(info) == G_FILE_TYPE_DIRECTORY)
            {
                return Kind::Folder;
            }
            if (type == "application/x-desktop")
            {
                return Kind::App;
            }
            if (StartsWith(type, "image/"))
            {
                return Kind::Image;
            }
            if (StartsWith(type, "video/"))
            {
                return Kind::Video;
            }
            if (StartsWith(type, "audio/"))
            {
                return Kind::Audio;
            }
            if (OneOf(type, {"application/zip", "application/x-tar", "application/gzip", "application/x-compressed-tar",
                    "application/x-7z-compressed", "application/vnd.rar", "application/x-rar", "application/x-xz",
                    "application/x-bzip2", "application/x-bzip2-compressed-tar", "application/x-xz-compressed-tar",
                    "application/zstd", "application/x-zstd-compressed-tar", "application/x-cd-image",
                    "application/x-rpm", "application/vnd.debian.binary-package", "application/java-archive",
                    "application/vnd.flatpak.ref", "application/vnd.appimage"}))
            {
                return Kind::Archive;
            }
            if (OneOf(type, {"application/pdf", "text/plain", "text/markdown", "application/rtf", "application/epub+zip",
                    "text/csv", "application/msword"}) ||
                StartsWith(type, "application/vnd.oasis.opendocument") ||
                StartsWith(type, "application/vnd.openxmlformats-officedocument") ||
                StartsWith(type, "application/vnd.ms-"))
            {
                return Kind::Document;
            }
            if (OneOf(type, {"application/json", "application/javascript", "text/javascript", "application/x-shellscript",
                    "text/html", "text/css", "application/xml", "text/xml", "application/x-yaml", "application/toml",
                    "application/x-executable", "application/x-sharedlib", "application/sql", "application/x-php"}) ||
                StartsWith(type, "text/x-"))
            {
                return Kind::Code;
            }
            return Kind::Other;
        }

        int CountChildren(GFile* directory, bool showHidden)
        {
            g_autoptr(GFileEnumerator) enumerator = g_file_enumerate_children(directory,
                G_FILE_ATTRIBUTE_STANDARD_NAME "," G_FILE_ATTRIBUTE_STANDARD_IS_HIDDEN "," G_FILE_ATTRIBUTE_STANDARD_IS_BACKUP,
                G_FILE_QUERY_INFO_NONE, nullptr, nullptr);
            if (enumerator == nullptr)
            {
                return 0;
            }
            int count = 0;
            while (count < MaxChildCount)
            {
                g_autoptr(GFileInfo) info = g_file_enumerator_next_file(enumerator, nullptr, nullptr);
                if (info == nullptr)
                {
                    break;
                }
                if (showHidden || (!g_file_info_get_is_hidden(info) && !g_file_info_get_is_backup(info)))
                {
                    ++count;
                }
            }
            return count;
        }

        std::string Thumbnail(GFileInfo* info, GFile* file)
        {
            const char* thumb = g_file_info_get_attribute_byte_string(info, G_FILE_ATTRIBUTE_THUMBNAIL_PATH);
            if (thumb != nullptr && g_file_info_get_attribute_boolean(info, G_FILE_ATTRIBUTE_THUMBNAIL_IS_VALID))
            {
                return thumb;
            }
            if (g_file_info_get_size(info) <= MaxDirectImageSize)
            {
                g_autofree char* path = g_file_get_path(file);
                return path ? path : "";
            }
            return {};
        }

        // A launcher shows its app's icon: a file is used as is, a themed name is
        // looked up later (the icon theme belongs to the main thread).
        void AppIcon(Entry& entry, GFile* file)
        {
            g_autofree char* path = g_file_get_path(file);
            if (path == nullptr)
            {
                return;
            }
            g_autoptr(GDesktopAppInfo) app = g_desktop_app_info_new_from_filename(path);
            GIcon* icon = app ? g_app_info_get_icon(G_APP_INFO(app)) : nullptr;
            if (icon == nullptr)
            {
                return;
            }
            if (G_IS_FILE_ICON(icon))
            {
                g_autofree char* iconPath = g_file_get_path(g_file_icon_get_file(G_FILE_ICON(icon)));
                entry.thumb = iconPath ? iconPath : "";
                return;
            }
            g_autofree char* serialized = g_icon_to_string(icon);
            entry.icon = serialized ? serialized : "";
        }

        void FillEntry(Entry& entry, GFileInfo* info, GFile* file, bool showHidden)
        {
            g_autofree char* uri = g_file_get_uri(file);
            g_autoptr(GDateTime) modified = g_file_info_get_modification_date_time(info);
            entry.name = g_file_info_get_display_name(info);
            g_autofree char* sortKey = g_utf8_collate_key_for_filename(entry.name.c_str(), -1);
            entry.sortKey = sortKey;
            entry.uri = uri;
            entry.kind = KindOf(info, MimeType(info));
            entry.size = static_cast<double>(g_file_info_get_size(info));
            entry.mtime = modified ? static_cast<double>(g_date_time_to_unix(modified)) : 0;
            if (g_file_info_get_is_symlink(info))
            {
                const char* target = g_file_info_get_symlink_target(info);
                entry.symlinkTarget = target ? target : "";
            }
            if (entry.kind == Kind::Folder)
            {
                entry.childCount = CountChildren(file, showHidden);
            }
            else if (entry.kind == Kind::Image)
            {
                entry.thumb = Thumbnail(info, file);
            }
            else if (entry.kind == Kind::App)
            {
                AppIcon(entry, file);
            }
        }

        struct StatJob
        {
            std::vector<std::string> uris;
            std::vector<Entry> entries;
            std::function<void(std::vector<Entry>)> done;
        };

        void StatInThread(GTask* task, gpointer, gpointer data, GCancellable* cancellable)
        {
            auto* job = static_cast<StatJob*>(data);
            job->entries.resize(job->uris.size());
            for (size_t i = 0; i < job->uris.size(); ++i)
            {
                Entry& entry = job->entries[i];
                g_autoptr(GFile) file = g_file_new_for_uri(job->uris[i].c_str());
                g_autoptr(GFileInfo) info = g_file_query_info(file, ListAttributes, G_FILE_QUERY_INFO_NONE, cancellable, nullptr);
                if (info == nullptr)
                {
                    g_autofree char* name = g_file_get_basename(file);
                    entry.name = name ? name : job->uris[i];
                    entry.uri = job->uris[i];
                    entry.missing = true;
                    continue;
                }
                FillEntry(entry, info, file, false);
            }
            g_task_return_boolean(task, TRUE);
        }

        struct ListJob
        {
            std::string uri;
            bool showHidden;
            int maxItems;
            FsService::Listed done;
        };

        void ListInThread(GTask* task, gpointer, gpointer data, GCancellable* cancellable)
        {
            auto* job = static_cast<ListJob*>(data);
            g_autoptr(GFile) directory = g_file_new_for_uri(job->uri.c_str());
            g_autoptr(GError) error = nullptr;

            g_autoptr(GFileInfo) directoryInfo = g_file_query_info(directory, G_FILE_ATTRIBUTE_STANDARD_DISPLAY_NAME,
                G_FILE_QUERY_INFO_NONE, cancellable, &error);
            if (directoryInfo == nullptr)
            {
                g_task_return_error(task, g_steal_pointer(&error));
                return;
            }

            g_autoptr(GFileEnumerator) enumerator = g_file_enumerate_children(directory, ListAttributes,
                G_FILE_QUERY_INFO_NONE, cancellable, &error);
            if (enumerator == nullptr)
            {
                g_task_return_error(task, g_steal_pointer(&error));
                return;
            }

            auto* listing = new Listing;
            listing->uri = job->uri;
            listing->name = g_file_info_get_display_name(directoryInfo);
            while (true)
            {
                g_autoptr(GFileInfo) info = g_file_enumerator_next_file(enumerator, cancellable, nullptr);
                if (info == nullptr)
                {
                    break;
                }
                if (!job->showHidden && (g_file_info_get_is_hidden(info) || g_file_info_get_is_backup(info)))
                {
                    continue;
                }
                if (static_cast<int>(listing->entries.size()) >= job->maxItems)
                {
                    listing->truncated = true;
                    break;
                }

                g_autoptr(GFile) child = g_file_get_child(directory, g_file_info_get_name(info));
                FillEntry(listing->entries.emplace_back(), info, child, job->showHidden);
            }

            g_task_return_pointer(task, listing, [](gpointer data) { delete static_cast<Listing*>(data); });
        }

        // Heap-held callback for Gio async operations.
        struct Pending
        {
            FsService::Done done;

            static gpointer Make(FsService::Done done) { return new Pending{std::move(done)}; }

            static void Finish(gpointer data, GError* error)
            {
                auto* pending = static_cast<Pending*>(data);
                pending->done(error ? error->message : "");
                delete pending;
            }
        };
    }

    FsService::~FsService()
    {
        if (m_debounce)
        {
            g_source_remove(m_debounce);
        }
        g_clear_object(&m_monitor);
    }

    void FsService::List(const std::string& uri, bool showHidden, int maxItems, Listed done)
    {
        auto* job = new ListJob{uri, showHidden, maxItems, std::move(done)};
        GTask* task = g_task_new(nullptr, nullptr,
            [](GObject*, GAsyncResult* result, gpointer data) {
                auto* job = static_cast<ListJob*>(data);
                g_autoptr(GError) error = nullptr;
                std::shared_ptr<Listing> listing{static_cast<Listing*>(g_task_propagate_pointer(G_TASK(result), &error))};
                job->done(std::move(listing), error ? error->message : "");
                delete job;
            },
            job);
        g_task_set_task_data(task, job, nullptr);
        g_task_run_in_thread(task, ListInThread);
        g_object_unref(task);
    }

    void FsService::Stat(std::vector<std::string> uris, std::function<void(std::vector<Entry> entries)> done)
    {
        auto* job = new StatJob{std::move(uris), {}, std::move(done)};
        GTask* task = g_task_new(nullptr, nullptr,
            [](GObject*, GAsyncResult*, gpointer data) {
                auto* job = static_cast<StatJob*>(data);
                job->done(std::move(job->entries));
                delete job;
            },
            job);
        g_task_set_task_data(task, job, nullptr);
        g_task_run_in_thread(task, StatInThread);
        g_object_unref(task);
    }

    void FsService::Open(const std::string& uri, GAppLaunchContext* context, Done done)
    {
        g_autoptr(GFile) file = g_file_new_for_uri(uri.c_str());
        g_autofree char* path = g_file_get_path(file);

        // Launchers on the desktop run their app instead of opening in an editor.
        if (path && g_str_has_suffix(path, ".desktop"))
        {
            if (g_autoptr(GDesktopAppInfo) app = g_desktop_app_info_new_from_filename(path))
            {
                g_autoptr(GError) error = nullptr;
                g_app_info_launch(G_APP_INFO(app), nullptr, context, &error);
                done(error ? error->message : "");
                return;
            }
        }

        g_app_info_launch_default_for_uri_async(uri.c_str(), context, nullptr,
            [](GObject*, GAsyncResult* result, gpointer data) {
                g_autoptr(GError) error = nullptr;
                g_app_info_launch_default_for_uri_finish(result, &error);
                Pending::Finish(data, error);
            },
            Pending::Make(std::move(done)));
    }

    void FsService::Trash(const std::string& uri, Done done)
    {
        g_autoptr(GFile) file = g_file_new_for_uri(uri.c_str());
        g_file_trash_async(file, G_PRIORITY_DEFAULT, nullptr,
            [](GObject* source, GAsyncResult* result, gpointer data) {
                g_autoptr(GError) error = nullptr;
                g_file_trash_finish(G_FILE(source), result, &error);
                Pending::Finish(data, error);
            },
            Pending::Make(std::move(done)));
    }

    void FsService::Rename(const std::string& uri, const std::string& name, Done done)
    {
        g_autoptr(GFile) file = g_file_new_for_uri(uri.c_str());
        g_file_set_display_name_async(file, name.c_str(), G_PRIORITY_DEFAULT, nullptr,
            [](GObject* source, GAsyncResult* result, gpointer data) {
                g_autoptr(GError) error = nullptr;
                g_autoptr(GFile) renamed = g_file_set_display_name_finish(G_FILE(source), result, &error);
                Pending::Finish(data, error);
            },
            Pending::Make(std::move(done)));
    }

    void FsService::MakeDirectory(const std::string& parentUri, const std::string& name, Done done)
    {
        g_autoptr(GFile) parent = g_file_new_for_uri(parentUri.c_str());
        g_autoptr(GFile) directory = g_file_get_child_for_display_name(parent, name.c_str(), nullptr);
        if (directory == nullptr)
        {
            done("Invalid folder name");
            return;
        }
        g_file_make_directory_async(directory, G_PRIORITY_DEFAULT, nullptr,
            [](GObject* source, GAsyncResult* result, gpointer data) {
                g_autoptr(GError) error = nullptr;
                g_file_make_directory_finish(G_FILE(source), result, &error);
                Pending::Finish(data, error);
            },
            Pending::Make(std::move(done)));
    }

    void FsService::ShowInFileManager(const std::string& uri, bool openFolder, Done done)
    {
        g_autoptr(GDBusConnection) bus = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, nullptr);
        if (bus == nullptr)
        {
            done("No session bus");
            return;
        }
        const std::array<const char*, 2> uris{uri.c_str(), nullptr};
        g_dbus_connection_call(bus, "org.freedesktop.FileManager1", "/org/freedesktop/FileManager1",
            "org.freedesktop.FileManager1", openFolder ? "ShowFolders" : "ShowItems",
            g_variant_new("(^ass)", uris.data(), ""), nullptr, G_DBUS_CALL_FLAGS_NONE, -1, nullptr,
            [](GObject* source, GAsyncResult* result, gpointer data) {
                g_autoptr(GError) error = nullptr;
                g_autoptr(GVariant) ret = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source), result, &error);
                Pending::Finish(data, error);
            },
            Pending::Make(std::move(done)));
    }

    void FsService::Watch(const std::string& uri, std::function<void(const std::string& uri)> changed)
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
            g_signal_connect(m_monitor, "changed", G_CALLBACK(&FsService::OnMonitorChanged), this);
        }
    }

    void FsService::Unwatch()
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

    void FsService::OnMonitorChanged(GFileMonitor*, GFile*, GFile*, GFileMonitorEvent event, gpointer data)
    {
        auto* self = static_cast<FsService*>(data);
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
        self->m_debounce = g_timeout_add(DebounceMs, &FsService::OnDebounce, self);
    }

    gboolean FsService::OnDebounce(gpointer data)
    {
        auto* self = static_cast<FsService*>(data);
        self->m_debounce = 0;
        if (self->m_changed)
        {
            self->m_changed(self->m_watchedUri);
        }
        return G_SOURCE_REMOVE;
    }
}
