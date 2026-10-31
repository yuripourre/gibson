#pragma once

#include "DirectoryLister.h"
#include "EntryReader.h"
#include "EntryStat.h"
#include "FileOps.h"
#include "FolderWatcher.h"
#include "FormatRegistry.h"

namespace Gibson
{
    // The file system as the app uses it: reading entries, listing folders,
    // looking up the world's files, watching the open folder, and changing files.
    struct FileServices
    {
        explicit FileServices(const FormatRegistry& formats)
            : reader{formats}
            , lister{reader}
            , stats{reader}
        {
        }

        EntryReader reader;
        DirectoryLister lister;
        EntryStat stats;
        FolderWatcher watcher;
        FileOps fileOps;
    };
}
