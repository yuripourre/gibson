#pragma once

#include <gio/gio.h>

#include <functional>
#include <string>

namespace Gibson
{
    // What can be done to a file. Each calls `done` on the main thread with
    // an empty string on success, or the reason it failed.
    class FileOps
    {
    public:
        using Done = std::function<void(const std::string& error)>;

        // With its default app; a launcher runs its app.
        void Open(const std::string& uri, GAppLaunchContext* context, Done done);
        void Trash(const std::string& uri, Done done);
        void Rename(const std::string& uri, const std::string& name, Done done);
        void MakeDirectory(const std::string& parentUri, const std::string& name, Done done);
        // Asks the file manager (org.freedesktop.FileManager1) to show the item,
        // or to open it when it is a folder and `openFolder` is set.
        void ShowInFileManager(const std::string& uri, bool openFolder, Done done);
    };
}
