#include "FileOps.h"

#include "Untrusted.h"

#include <glib/gstdio.h>

#ifndef _WIN32
#include <gio/gdesktopappinfo.h>
#else
#include <windows.h>
#include <shellapi.h>
#endif

#include <array>
#include <string>
#include <vector>

namespace Gibson
{
    namespace
    {
        // Heap-held callback for Gio async operations.
        struct Pending
        {
            FileOps::Done done;

            static gpointer Make(FileOps::Done done) { return new Pending{std::move(done)}; }

            static void Finish(gpointer data, GError* error)
            {
                auto* pending = static_cast<Pending*>(data);
                pending->done(error ? error->message : "");
                delete pending;
            }
        };
    }

#ifndef _WIN32
    bool TrustedLauncher(const std::string& path)
    {
        // Installed: in an applications folder of the XDG data folders, where only
        // a package manager, Flatpak or the user's own tools put launchers.
        std::vector<std::string> folders{std::string(g_get_user_data_dir()) + "/applications/"};
        for (const char* const* dir = g_get_system_data_dirs(); *dir != nullptr; ++dir)
        {
            folders.push_back(std::string(*dir) + "/applications/");
        }
        for (const std::string& folder : folders)
        {
            if (path.starts_with(folder))
            {
                return true;
            }
        }
        // Anywhere else only once marked executable ("Allow Launching" in Files):
        // a browser never sets that on a download.
        return g_access(path.c_str(), X_OK) == 0;
    }
#endif

    void FileOps::Open(const std::string& uri, GAppLaunchContext* context, Done done)
    {
        g_autoptr(GFile) file = g_file_new_for_uri(uri.c_str());
        g_autofree char* path = g_file_get_path(file);

        // From another computer: a program is not opened at all (its handler might
        // run it: Wine, Java, an installer), a launcher or script is read, never run.
        const ForeignKind foreign = path && FromAnotherComputer(path) ? KindOfForeignFile(path) : ForeignKind::Plain;
        if (foreign == ForeignKind::Program)
        {
            done("This is a program from another computer, so Gibson will not open it. Look at it in its folder instead.");
            return;
        }
#ifndef _WIN32
        // A launcher runs its app only when it is trusted, as GNOME asks (TrustedLauncher):
        // an invoice.pdf.desktop downloaded from the web is read in an editor, not run.
        const bool launcher = path && g_str_has_suffix(path, ".desktop");
        const bool trustedLauncher = launcher && TrustedLauncher(path);
#else
        const bool launcher = false;
        const bool trustedLauncher = false;
#endif
        if (foreign == ForeignKind::Text || (launcher && !trustedLauncher))
        {
            g_autoptr(GAppInfo) editor = g_app_info_get_default_for_type("text/plain", FALSE);
            GList* files = g_list_append(nullptr, file);
            g_autoptr(GError) error = nullptr;
            const bool ok = editor && g_app_info_launch(editor, files, context, &error);
            g_list_free(files);
            done(ok ? "" : (error ? error->message : "No text editor to show it in"));
            return;
        }
#ifndef _WIN32
        if (trustedLauncher)
        {
            if (g_autoptr(GDesktopAppInfo) app = g_desktop_app_info_new_from_filename(path))
            {
                g_autoptr(GError) error = nullptr;
                g_app_info_launch(G_APP_INFO(app), nullptr, context, &error);
                done(error ? error->message : "");
                return;
            }
        }
#endif

        g_app_info_launch_default_for_uri_async(uri.c_str(), context, nullptr,
            [](GObject*, GAsyncResult* result, gpointer data) {
                g_autoptr(GError) error = nullptr;
                g_app_info_launch_default_for_uri_finish(result, &error);
                Pending::Finish(data, error);
            },
            Pending::Make(std::move(done)));
    }

    void FileOps::Trash(const std::string& uri, Done done)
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

    void FileOps::Rename(const std::string& uri, const std::string& name, Done done)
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

    void FileOps::MakeDirectory(const std::string& parentUri, const std::string& name, Done done)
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

    void FileOps::ShowInFileManager(const std::string& uri, bool openFolder, Done done)
    {
#ifdef _WIN32
        g_autofree char* path = g_filename_from_uri(uri.c_str(), nullptr, nullptr);
        if (path == nullptr)
        {
            done("bad path");
            return;
        }
        const std::string arguments = openFolder ? std::string("\"") + path + "\"" : std::string("/select,\"") + path + "\"";
        const HINSTANCE opened = ShellExecuteA(nullptr, "open", "explorer.exe", arguments.c_str(), nullptr, SW_SHOWNORMAL);
        done(reinterpret_cast<intptr_t>(opened) > 32 ? "" : "Cannot show it in the file manager");
        return;
#else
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
#endif
    }
}
