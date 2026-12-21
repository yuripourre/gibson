# PipeWire window pictures are Mutter's, and the GNOME extension makes the
# window the desktop. On Windows Gibson does both itself (win/).
if(WIN32)
    set(GIBSON_UI_STREAMS
        win/CoverWatch.cpp
        win/DesktopWindow.cpp
        win/TrayNotifier.cpp
        win/WindowStreams.cpp
        win/WinEvents.cpp
        win/WinShell.cpp)
    set(GIBSON_UI_PIPEWIRE gibson_desktop)
else()
    set(GIBSON_UI_STREAMS WindowStreams.cpp)
    set(GIBSON_UI_PIPEWIRE PkgConfig::PIPEWIRE)
endif()

set(GIBSON_UI_WEB)
set(GIBSON_UI_DESK)
if(NOT WIN32)
    set(GIBSON_UI_DESK gibson_desk)
endif()
set(GIBSON_UI_WEB_SOURCES)
if(NOT WIN32)
    set(GIBSON_UI_WEB gibson_webhost gibson_web)
    set(GIBSON_UI_WEB_SOURCES WebWindows.cpp)
endif()

gibson_package(ui
    SOURCES
        actions/ActionGroup.cpp
        actions/ActionRegistry.cpp
        kinds/CommandKindUi.cpp
        kinds/LabelKindUi.cpp
        kinds/ObjectKindUi.cpp
        kinds/UrlKindUi.cpp
        sharing/DoorActions.cpp
        sharing/HostActions.cpp
        sharing/HostSetup.cpp
        sharing/PeerDirectory.cpp
        sharing/RemoteFiles.cpp
        sharing/RemoteRuns.cpp
        sharing/RemoteSessions.cpp
        sharing/ShareFiles.cpp
        sharing/ShowPreview.cpp
        sharing/ShareHost.cpp
        sharing/PrismModels.cpp
        sharing/ShareNotifier.cpp
        sharing/UpdateActions.cpp
        sharing/WorkerActions.cpp
        CommandActions.cpp
        CpuModelActions.cpp
        LookActions.cpp
        ObjectAssigner.cpp
        ObjectEditor.cpp
        ObjectLookup.cpp
        ObjectPlacer.cpp
        App.cpp
        AppIcons.cpp
        Arrival.cpp
        Clipboard.cpp
        ContextMenu.cpp
        Describe.cpp
        DropTarget.cpp
        FileActions.cpp
        FormDialog.cpp
        FrameLoop.cpp
        Highlights.cpp
        HeldKeys.cpp
        KeyboardInput.cpp
        Keymap.cpp
        LiveMarks.cpp
        LocationPrompt.cpp
        Menus.cpp
        NameDialog.cpp
        BrowseLoader.cpp
        NavigationStack.cpp
        Navigator.cpp
        WorldLoader.cpp
        ObjectDrag.cpp
        Places.cpp
        PauseControl.cpp
        PointerInput.cpp
        Presenter.cpp
        Selection.cpp
        ShareUri.cpp
        Sharing.cpp
        ShowPlayer.cpp
        ShellBridge.cpp
        StocksFeed.cpp
        FeedThread.cpp
        NetworkFeeds.cpp
        ThemeWatch.cpp
        Walking.cpp
        Window.cpp
        WebTerminals.cpp
        WebCli.cpp
        ${GIBSON_UI_WEB_SOURCES}
        WindowPreviews.cpp
        ${GIBSON_UI_STREAMS}
        WorldActions.cpp
    DEPENDS
        gibson_attach
        gibson_config
        gibson_formats
        gibson_landscape
        gibson_llm
        gibson_share
        ${GIBSON_UI_WEB}
        ${GIBSON_UI_DESK}
        gibson_world
        PkgConfig::GTK
        ${GIBSON_UI_PIPEWIRE})
