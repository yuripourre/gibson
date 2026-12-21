# The browser terminals' server as the desktop and the service run it. POSIX only.
gibson_package(webhost
    SOURCES
        WebHost.cpp
    DEPENDS
        gibson_web
        gibson_share
        gibson_util)
