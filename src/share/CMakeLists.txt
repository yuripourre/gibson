if(WIN32)
    set(GIBSON_SHARE_FS win/ShareFs.cpp)
    set(GIBSON_SHARE_WIN win/Net.cpp win/LocalPipe.cpp win/WifiScan.cpp)
else()
    set(GIBSON_SHARE_FS ShareFs.cpp)
    set(GIBSON_SHARE_WIN WifiScan.cpp)
endif()

gibson_package(share
    SOURCES
        BuiltinProtocol.cpp
        BulkClient.cpp
        BulkRouter.cpp
        BulkServer.cpp
        Channel.cpp
        Transport.cpp
        ChannelTracker.cpp
        ConnectionRouter.cpp
        ControlLink.cpp
        ControlRouter.cpp
        DeviceName.cpp
        Discovery.cpp
        FetchCache.cpp
        GenJobs.cpp
        GenSlots.cpp
        Generation.cpp
        GuardedPeerBook.cpp
        HostProbe.cpp
        Identity.cpp
        PrivateFile.cpp
        WebCertificate.cpp
        LinkManager.cpp
        LinkRegistry.cpp
        Listener.cpp
        LocalApi.cpp
        Names.cpp
        DeviceInfo.cpp
        DeviceIcons.cpp
        DeviceInventory.cpp
        DeviceRisk.cpp
        ExposureCheck.cpp
        SecurityChecks.cpp
        NeighbourParsers.cpp
        NeighbourScan.cpp
        PortCheck.cpp
        Net.cpp
        PeerBook.cpp
        PeerTable.cpp
        PrismMeshes.cpp
        RemoteExec.cpp
        SelfStats.cpp
        SendPlan.cpp
        SendQueues.cpp
        Show.cpp
        ShareSetup.cpp
        ShareClient.cpp
        ShareFolderWatch.cpp
        ${GIBSON_SHARE_FS}
        ShareService.cpp
        ${GIBSON_SHARE_WIN}
        SleepWatch.cpp
        StatsExchange.cpp
        UpdateCommands.cpp
        UpdateInbox.cpp
        Wire.cpp
        WorkerPool.cpp
        Plugin.cpp
        handlers/ConnectionHandlers.cpp
        handlers/ControlHandlers.cpp
        handlers/ExecHandler.cpp
        handlers/FileHandlers.cpp
        handlers/GenHandler.cpp
        handlers/GenJobHandlers.cpp
        handlers/PrismHandlers.cpp
        handlers/ShowHandler.cpp
        handlers/UpdateHandler.cpp
    DEPENDS
        gibson_model
        gibson_system
        gibson_util
        PkgConfig::GLIB
        PkgConfig::CRYPTO)

# macOS: the Computer Name (DeviceName), from the system configuration.
if(APPLE)
    target_link_libraries(gibson_share PUBLIC "-framework SystemConfiguration" "-framework CoreFoundation")
endif()
