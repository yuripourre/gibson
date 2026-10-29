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

# Everything but main(), shared by the app and the tests.
add_library(gibson_core STATIC
    src/App.cpp
    src/Camera.cpp
    src/CommandRunner.cpp
    src/Config.cpp
    src/FsService.cpp
    src/Geometry.cpp
    src/GlRenderer.cpp
    src/Landscape.cpp
    src/Layout.cpp
    src/Navigation.cpp
    src/Popups.cpp
    src/Scene.cpp
    src/Signs.cpp
    src/SystemMonitor.cpp
    src/TextAtlas.cpp
    src/Thumbs.cpp
    src/Window.cpp
    src/World.cpp)
target_include_directories(gibson_core PUBLIC src)
target_compile_options(gibson_core PRIVATE -Wall -Wextra)
target_link_libraries(gibson_core PUBLIC PkgConfig::GIBSON_DEPS)

add_executable(gibson src/main.cpp)
target_compile_options(gibson PRIVATE -Wall -Wextra)
target_link_libraries(gibson PRIVATE gibson_core)

option(GIBSON_TESTS "Build the unit tests (needs GoogleTest)" ON)
if(GIBSON_TESTS)
    find_package(GTest)
    if(GTest_FOUND)
        enable_testing()
        add_executable(gibson_tests
            tests/CameraTest.cpp
            tests/FormatTest.cpp
            tests/GeometryTest.cpp
            tests/LayoutTest.cpp
            tests/MathTest.cpp
            tests/NavigationTest.cpp
            tests/SceneTest.cpp
            tests/SignsTest.cpp)
        target_compile_options(gibson_tests PRIVATE -Wall -Wextra)
        target_compile_definitions(gibson_tests PRIVATE GIBSON_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
        target_link_libraries(gibson_tests PRIVATE gibson_core GTest::gtest_main)
        include(GoogleTest)
        gtest_discover_tests(gibson_tests)
    else()
        message(STATUS "GoogleTest not found; unit tests are off (Fedora: sudo dnf install gtest-devel)")
    endif()
endif()
