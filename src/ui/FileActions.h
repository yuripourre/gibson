#pragma once

#include "AppContext.h"
#include "actions/ActionRegistry.h"

#include <string>

namespace Gibson
{
    // Opening things, and what can be done to files in rooms. An empty uri
    // means the current folder.
    class FileActions
    {
    public:
        explicit FileActions(AppContext& app);

        // Folders fly in, commands run, anything else opens in its app.
        void Activate(int index);
        void OpenEntry(const std::string& uri);
        void TrashEntry(const std::string& uri);
        void RenameEntry(const std::string& uri);
        void NewFolder();
        void CopyPath(const std::string& uri);
        void ShowInFiles(const std::string& uri, bool open);

        // open, rename, trash, copy-path, show-in-files, new-folder.
        void Register(ActionRegistry& actions);

    private:
        AppContext& m_app;
    };
}
