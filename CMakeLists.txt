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

# Everything but main(), shared by the app and the tests. Layers, lowest first:
# util (no dependencies), system and world (Gio), render (GL), landscape, ui (GTK).
set(GIBSON_LAYERS util system world render landscape ui)
add_library(gibson_core STATIC
    src/util/Format.cpp
    src/util/Text.cpp
    src/util/Uris.cpp
    src/system/CommandLaunch.cpp
    src/system/CommandRunner.cpp
    src/system/FillTrend.cpp
    src/system/Containers.cpp
    src/system/ProcParsers.cpp
    src/system/Sensors.cpp
    src/system/SystemMonitor.cpp
    src/world/Config.cpp
    src/world/FsService.cpp
    src/world/Navigation.cpp
    src/world/World.cpp
    src/world/WorldEntries.cpp
    src/render/Camera.cpp
    src/render/Culling.cpp
    src/render/Geometry.cpp
    src/render/GlRenderer.cpp
    src/render/GpuTimer.cpp
    src/render/Layout.cpp
    src/render/Scene.cpp
    src/render/Shaders.cpp
    src/render/TextAtlas.cpp
    src/render/Thumbs.cpp
    src/landscape/Apps.cpp
    src/landscape/Circuits.cpp
    src/landscape/ContainerYard.cpp
    src/landscape/CommandGauges.cpp
    src/landscape/LandParts.cpp
    src/landscape/MemoryTank.cpp
    src/landscape/Landscape.cpp
    src/landscape/Obelisk.cpp
    src/landscape/River.cpp
    src/landscape/Sky.cpp
    src/landscape/Wall.cpp
    src/ui/App.cpp
    src/ui/Describe.cpp
    src/ui/FileActions.cpp
    src/ui/FrameLoop.cpp
    src/ui/Highlights.cpp
    src/ui/Input.cpp
    src/ui/Keymap.cpp
    src/ui/LiveMarks.cpp
    src/ui/Navigator.cpp
    src/ui/Popups.cpp
    src/ui/Selection.cpp
    src/ui/WorldActions.cpp
    src/ui/Window.cpp)
list(TRANSFORM GIBSON_LAYERS PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/src/" OUTPUT_VARIABLE GIBSON_INCLUDE_DIRS)
target_include_directories(gibson_core PUBLIC ${GIBSON_INCLUDE_DIRS})
target_compile_options(gibson_core PRIVATE -Wall -Wextra)
target_link_libraries(gibson_core PUBLIC PkgConfig::GIBSON_DEPS)

add_executable(gibson src/ui/main.cpp)
target_compile_options(gibson PRIVATE -Wall -Wextra)
target_link_libraries(gibson PRIVATE gibson_core)

option(GIBSON_TESTS "Build the unit tests (needs GoogleTest)" ON)
if(GIBSON_TESTS)
    find_package(GTest)
    if(GTest_FOUND)
        enable_testing()
        add_executable(gibson_tests
            tests/CameraTest.cpp
            tests/CullingTest.cpp
            tests/CommandLaunchTest.cpp
            tests/DescribeTest.cpp
            tests/ConfigTest.cpp
            tests/FormatTest.cpp
            tests/GlBatchTest.cpp
            tests/KeymapTest.cpp
            tests/GeometryTest.cpp
            tests/LandscapeTest.cpp
            tests/LayoutTest.cpp
            tests/MathTest.cpp
            tests/NavigationTest.cpp
            tests/ProcParsersTest.cpp
            tests/SceneTest.cpp
            tests/SelectionTest.cpp
            tests/TextTest.cpp
            tests/UrisTest.cpp
            tests/WorldEntriesTest.cpp
            tests/WorldTest.cpp)
        target_compile_options(gibson_tests PRIVATE -Wall -Wextra)
        target_compile_definitions(gibson_tests PRIVATE GIBSON_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
        target_link_libraries(gibson_tests PRIVATE gibson_core GTest::gtest_main)
        include(GoogleTest)
        gtest_discover_tests(gibson_tests)
    else()
        message(STATUS "GoogleTest not found; unit tests are off (Fedora: sudo dnf install gtest-devel)")
    endif()
endif()
