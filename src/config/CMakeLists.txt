# gibson.conf: what it says, and changing one key while keeping the rest.
# Its own package so a computer with no screen reads it without the world's.
gibson_package(config
    SOURCES
        Config.cpp
    DEPENDS
        gibson_util
        PkgConfig::GLIB)
