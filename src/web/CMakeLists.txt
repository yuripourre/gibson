# The browser terminals: HTTP, a PIN, and read-only views, tmux sessions'
# output among them. POSIX only; Windows has no tmux.
set(GIBSON_WEB_ASSETS
    /:${CMAKE_CURRENT_SOURCE_DIR}/assets/index.html
    /assets/app.js:${CMAKE_CURRENT_SOURCE_DIR}/assets/app.js
    /assets/app.css:${CMAKE_CURRENT_SOURCE_DIR}/assets/app.css)
set(GIBSON_WEB_ASSET_DEPS)
foreach(entry IN LISTS GIBSON_WEB_ASSETS)
    string(REGEX REPLACE "^[^:]*:" "" source "${entry}")
    list(APPEND GIBSON_WEB_ASSET_DEPS "${source}")
endforeach()
list(JOIN GIBSON_WEB_ASSETS "@@" GIBSON_WEB_ASSET_LIST)
set(GIBSON_WEB_GENERATED ${CMAKE_CURRENT_BINARY_DIR}/WebAssets.cpp)
add_custom_command(
    OUTPUT ${GIBSON_WEB_GENERATED}
    COMMAND ${CMAKE_COMMAND} "-DOUT=${GIBSON_WEB_GENERATED}" "-DFILES=${GIBSON_WEB_ASSET_LIST}" -P ${CMAKE_CURRENT_SOURCE_DIR}/embed.cmake
    DEPENDS ${GIBSON_WEB_ASSET_DEPS} ${CMAKE_CURRENT_SOURCE_DIR}/embed.cmake
    COMMENT "Embedding the terminal page")

gibson_package(web
    SOURCES
        Qr.cpp
        ${CMAKE_SOURCE_DIR}/third_party/qrcodegen/qrcodegen.cpp
        Tmux.cpp
        WebAssetsFind.cpp
        WebAuth.cpp
        WebPeers.cpp
        WebSignIn.cpp
        WebServer.cpp
        WebStream.cpp
        WebWindowFeed.cpp
        ${GIBSON_WEB_GENERATED}
    DEPENDS
        gibson_system
        PkgConfig::GLIB)

target_include_directories(gibson_web PRIVATE ${CMAKE_SOURCE_DIR}/third_party/qrcodegen)
# The Qr.h users need only the wrapper; the vendored library stays private.
set_source_files_properties(${CMAKE_SOURCE_DIR}/third_party/qrcodegen/qrcodegen.cpp PROPERTIES COMPILE_OPTIONS "-w")
