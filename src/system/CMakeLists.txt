set(GIBSON_SYSTEM_WIN)
set(GIBSON_SYSTEM_POSIX Pty.cpp)
if(WIN32)
    set(GIBSON_SYSTEM_WIN win/Probes.cpp win/TopWindows.cpp)
    set(GIBSON_SYSTEM_POSIX)
elseif(APPLE)
    # CPU, memory, disks, interfaces and their counters (macOS has no /proc or /sys).
    set(GIBSON_SYSTEM_WIN mac/Probes.cpp)
endif()

gibson_package(system
    SOURCES
        Advance.cpp
        CgroupParsers.cpp
        CommandLaunch.cpp
        CommandRunner.cpp
        CpuParsers.cpp
        DiskParsers.cpp
        HostFiles.cpp
        MemoryParsers.cpp
        NetParsers.cpp
        Nvml.cpp
        ServiceCatalog.cpp
        ProcessParsers.cpp
        VideoParsers.cpp
        WindowRules.cpp
        Sampler.cpp
        Stocks.cpp
        SystemMonitor.cpp
        probes/AppProbe.cpp
        probes/ContainerProbe.cpp
        probes/CpuProbe.cpp
        probes/DiskProbe.cpp
        probes/LinkProbe.cpp
        probes/MemoryProbe.cpp
        probes/NetworkProbe.cpp
        probes/SocketOwnerProbe.cpp
        probes/PressureProbe.cpp
        probes/ServiceProbe.cpp
        probes/ThermalProbe.cpp
        probes/VideoProbe.cpp
        ${GIBSON_SYSTEM_WIN}
        ${GIBSON_SYSTEM_POSIX}
    DEPENDS
        gibson_util
        PkgConfig::GLIB
        ${CMAKE_DL_LIBS})
