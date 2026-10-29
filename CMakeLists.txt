cmake_minimum_required(VERSION 3.21)

project(Gibson CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

find_package(PkgConfig REQUIRED)
pkg_check_modules(GIBSON_DEPS REQUIRED IMPORTED_TARGET gtk4 epoxy pangocairo gio-unix-2.0 gdk-pixbuf-2.0)

add_executable(gibson
    src/main.cpp
    src/App.cpp
    src/Camera.cpp
    src/Config.cpp
    src/FsService.cpp
    src/Geometry.cpp
    src/GlRenderer.cpp
    src/Layout.cpp
    src/Popups.cpp
    src/Scene.cpp
    src/TextAtlas.cpp
    src/Thumbs.cpp
    src/Window.cpp)

target_compile_options(gibson PRIVATE -Wall -Wextra)
target_link_libraries(gibson PRIVATE PkgConfig::GIBSON_DEPS)
