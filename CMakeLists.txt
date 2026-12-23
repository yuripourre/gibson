cmake_minimum_required(VERSION 3.21)

project(Gibson CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

# AddressSanitizer and UndefinedBehaviorSanitizer for every target (`make test-asan`):
# a use after free, an overflow or undefined behaviour stops the program at that line.
option(GIBSON_SANITIZE "Build with AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
if(GIBSON_SANITIZE)
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=undefined)
    add_link_options(-fsanitize=address,undefined)
endif()

# Only what a computer with no screen runs (gibson, gibson-gen,
# gibson-exec, gibson-attach): no GTK, GL, Pango or PipeWire to install.
option(GIBSON_HEADLESS "Build only the programs that need no display" OFF)
if(GIBSON_HEADLESS AND WIN32)
    message(FATAL_ERROR "GIBSON_HEADLESS is for Linux and macOS; Windows builds the desktop")
endif()
# macOS runs Gibson with no screen only (the desktop is GNOME's or Windows'):
# gibson as a launchd agent, with the terminal programs beside it.
if(APPLE AND NOT GIBSON_HEADLESS)
    message(STATUS "macOS: building the headless programs only (GIBSON_HEADLESS=ON)")
    set(GIBSON_HEADLESS ON CACHE BOOL "Build only the programs that need no display" FORCE)
endif()

find_package(PkgConfig REQUIRED)
if(WIN32)
    # gio-unix and PipeWire are the GNOME session. Windows uses Gio, and no live window pictures.
    pkg_check_modules(GLIB REQUIRED IMPORTED_TARGET glib-2.0 gio-2.0)
else()
    pkg_check_modules(GLIB REQUIRED IMPORTED_TARGET glib-2.0 gio-2.0 gio-unix-2.0)
endif()
if(NOT GIBSON_HEADLESS)
    pkg_check_modules(GRAPHICS REQUIRED IMPORTED_TARGET epoxy pangocairo gdk-pixbuf-2.0)
endif()
# Decoding a 3D model's textures (meshes), without the rest of GRAPHICS; the
# headless programs show no models.
if(NOT GIBSON_HEADLESS)
    pkg_check_modules(PIXBUF REQUIRED IMPORTED_TARGET gdk-pixbuf-2.0)
endif()
if(NOT GIBSON_HEADLESS)
    pkg_check_modules(GTK REQUIRED IMPORTED_TARGET gtk4)
endif()
# Making this machine's certificate (the TLS itself is Gio's, through glib-networking).
pkg_check_modules(CRYPTO REQUIRED IMPORTED_TARGET libcrypto)
if(NOT WIN32 AND NOT GIBSON_HEADLESS)
    # Live images of the open windows (Mutter sends them through PipeWire).
    pkg_check_modules(PIPEWIRE REQUIRED IMPORTED_TARGET libpipewire-0.3)
endif()

# Winsock, adapters, disks, services and the process APIs the Windows backend calls,
# and the window manager's (DWM, GDI, subclassing, sessions) for being the desktop.
if(WIN32)
    add_library(gibson_win INTERFACE)
    target_compile_definitions(gibson_win INTERFACE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00)
    target_link_libraries(gibson_win INTERFACE ws2_32 iphlpapi wlanapi pdh dxgi ole32 oleaut32 wbemuuid advapi32 shell32 powrprof psapi user32
        dwmapi gdi32 comctl32 wtsapi32 uuid)
endif()

# A package is a static library seeing only its own headers and those of the
# packages it names, so reaching into another package fails to compile:
#
#   gibson_package(<name> SOURCES <files...> [DEPENDS <targets...>])
#
# Packages, lowest first (each uses only those before it):
#   util       math, text, formatting, uris
#   desktop    being the desktop on Windows: the launcher's restarts, the window's place
#   model      entries, shapes, the theme and the format interfaces: no I/O
#   meshes     3D model import: STL, OBJ, glTF; fit, simplify and cache
#   formats    the built-in file formats: how each is matched, modelled, shown
#   system     /proc, sysfs and cgroups; running commands
#   config     gibson.conf
#   world      the placed objects and the file system (Gio)
#   share      other Gibsons on the network: presence, pairing, sharing one folder
#   llm        the OpenAI-compatible endpoint that sends requests to paired computers serving the model
#   web        browser terminals: read-only views over HTTP, tmux sessions of commands among them (not on Windows)
#   gen        gibson-gen, asking a paired computer to generate assets (no GTK)
#   exec       gibson-exec, running a command on a paired computer (no GTK)
#   render     layout, scene, camera and the OpenGL renderer
#   landscape  the live system, built around the world
#   attach     the local socket between Gibson and the gibson-attach bridge in a terminal
#   ui         the GTK window and the app's parts
#   headless   gibson: sharing with no screen (no GTK; Linux and macOS)
function(gibson_package name)
    cmake_parse_arguments(PACKAGE "" "" "SOURCES;DEPENDS" ${ARGN})
    if(PACKAGE_SOURCES)
        add_library(gibson_${name} STATIC ${PACKAGE_SOURCES})
        target_include_directories(gibson_${name} PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
        target_link_libraries(gibson_${name} PUBLIC ${PACKAGE_DEPENDS})
        target_compile_options(gibson_${name} PRIVATE -Wall -Wextra)
    else()
        add_library(gibson_${name} INTERFACE)
        target_include_directories(gibson_${name} INTERFACE ${CMAKE_CURRENT_SOURCE_DIR})
        target_link_libraries(gibson_${name} INTERFACE ${PACKAGE_DEPENDS})
    endif()
endfunction()

add_subdirectory(src/util)
add_subdirectory(src/config)
add_subdirectory(src/model)
# What only the desktop needs: being the desktop on Windows, 3D models, the
# file formats and the world. A computer with no screen skips their compiling.
if(NOT GIBSON_HEADLESS)
    add_subdirectory(src/desktop)
    add_subdirectory(src/meshes)
    add_subdirectory(src/formats)
endif()
add_subdirectory(src/system)
if(NOT GIBSON_HEADLESS)
    add_subdirectory(src/world)
endif()
add_subdirectory(src/share)
if(NOT WIN32)
    add_subdirectory(src/desk)
endif()
if(NOT WIN32)
    add_subdirectory(src/web)
    add_subdirectory(src/webhost)
endif()
add_subdirectory(src/llm)
add_subdirectory(src/gen)
add_subdirectory(src/exec)
add_subdirectory(src/audit)
add_subdirectory(src/attach)
if(NOT GIBSON_HEADLESS)
    add_subdirectory(src/render)
    add_subdirectory(src/landscape)
    add_subdirectory(src/ui)

    add_executable(gibson-desktop src/ui/main.cpp)
    target_compile_options(gibson-desktop PRIVATE -Wall -Wextra)
    target_link_libraries(gibson-desktop PRIVATE gibson_ui)
endif()
if(NOT WIN32)
    add_subdirectory(src/headless)
endif()

# Windows: starts Gibson as the desktop at login (the Run key) and again when
# it exits, as the GNOME extension does. A GUI program with no console, linked
# statically: at login the MSYS2 DLLs are not on PATH yet.
if(WIN32)
    add_executable(gibson-supervisor WIN32 src/desktop/win/main.cpp)
    target_compile_options(gibson-supervisor PRIVATE -Wall -Wextra)
    target_include_directories(gibson-supervisor PRIVATE src/util)
    target_compile_definitions(gibson-supervisor PRIVATE UNICODE _UNICODE)
    target_link_options(gibson-supervisor PRIVATE -static -municode)
    target_link_libraries(gibson-supervisor PRIVATE gibson_desktop)
endif()

option(GIBSON_TESTS "Build the unit tests (needs GoogleTest)" ON)
# An update, or a copy, may come without tests/: then there is nothing to build.
if(GIBSON_TESTS AND NOT EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt)
    message(STATUS "No tests/ folder; unit tests are off")
elseif(GIBSON_TESTS)
    find_package(GTest)
    if(GTest_FOUND)
        enable_testing()
        add_subdirectory(tests)
    else()
        message(STATUS "GoogleTest not found; unit tests are off (Fedora: sudo dnf install gtest-devel)")
    endif()
endif()
