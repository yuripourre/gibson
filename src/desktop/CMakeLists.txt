# Being the desktop on Windows, where no shell extension does it: restarting
# Gibson (gibson-supervisor), and placing its window over the desktop icons.
# Links no GLib, so gibson-supervisor.exe starts from the Run key on its own.
gibson_package(desktop
    SOURCES
        Backoff.cpp
        LauncherConfig.cpp
        $<$<BOOL:${WIN32}>:win/Placement.cpp>
    DEPENDS
        $<$<BOOL:${WIN32}>:gibson_win>)
