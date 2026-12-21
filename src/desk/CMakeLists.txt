# The desk link: the desktop as a shell over the Gibson service on the same computer
# (DeskWire.h). The service serves it (DeskServer), the desktop is its client (DeskClient).
gibson_package(desk
    SOURCES
        DeskClient.cpp
        DeskLink.cpp
        DeskServer.cpp
        DeskWire.cpp
    DEPENDS
        gibson_share)
