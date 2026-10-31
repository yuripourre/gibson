#pragma once

#include "Camera.h"
#include "CommandRunner.h"
#include "Config.h"
#include "FormatRegistry.h"
#include "DirectoryLister.h"
#include "EntryReader.h"
#include "EntryStat.h"
#include "FileOps.h"
#include "FolderWatcher.h"
#include "GlRenderer.h"
#include "Landscape.h"
#include "Scene.h"
#include "SystemMonitor.h"
#include "Window.h"
#include "ModelStore.h"
#include "World.h"

#include <memory>
#include <optional>
#include <string>

namespace Gibson
{
    struct Options
    {
        bool windowed{false};
        std::string root;
    };

    class FileActions;
    class FrameLoop;
    class Highlights;
    class LiveMarks;
    class Navigator;
    class Sharing;
    class WorldActions;

    // What the parts of the app share: the services, a few flags, and each
    // other. App owns it and the parts; every part holds a reference.
    struct AppContext
    {
        explicit AppContext(Options options);

        Options options;
        Config config;
        // Every kind of entry, and how each looks and behaves. Made first:
        // the scene and the file service use it.
        FormatRegistry formats;
        // Made after the parts exist, since its callbacks reach them.
        std::unique_ptr<Window> window;
        GlRenderer renderer;
        Scene scene;
        Camera camera;
        // The file system: reading entries, listing folders, looking up the
        // world's files, watching the open folder, and changing files.
        EntryReader reader;
        DirectoryLister lister;
        EntryStat stats;
        FolderWatcher watcher;
        FileOps fileOps;
        World world;
        ModelStore models;
        CommandRunner commands;
        SystemMonitor monitor;
        Landscape landscape;

        bool dark{true};
        // A GL context exists.
        bool realized{};
        // Covered by a maximized window or the lock screen: nothing runs.
        bool paused{};
        // What the context menu was opened on, and where on the floor.
        std::string menuUri;
        std::optional<Vec3> menuPoint;

        FrameLoop* frames{};
        Highlights* highlights{};
        Navigator* navigator{};
        LiveMarks* marks{};
        FileActions* files{};
        WorldActions* worldActions{};
        // Null when sharing is off or not running.
        Sharing* sharing{};
    };
}
