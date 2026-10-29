include(GoogleTest)

# One test program per package, linking only that package:
#
#   gibson_tests(<package> <test files...>)
function(gibson_tests package)
    add_executable(gibson_${package}_tests ${ARGN})
    target_compile_options(gibson_${package}_tests PRIVATE -Wall -Wextra)
    target_include_directories(gibson_${package}_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/support)
    target_link_libraries(gibson_${package}_tests PRIVATE gibson_${package} GTest::gtest_main)
    gtest_discover_tests(gibson_${package}_tests)
endfunction()

gibson_tests(util
    util/FormatTest.cpp
    util/MathTest.cpp
    util/TextTest.cpp
    util/UrisTest.cpp)
gibson_tests(system
    system/CommandLaunchTest.cpp
    system/ProcParsersTest.cpp)
gibson_tests(world
    world/ConfigTest.cpp
    world/NavigationTest.cpp
    world/WorldEntriesTest.cpp
    world/WorldTest.cpp)
gibson_tests(render
    render/CameraTest.cpp
    render/CullingTest.cpp
    render/GeometryTest.cpp
    render/GlBatchTest.cpp
    render/LayoutTest.cpp
    render/SceneTest.cpp)
gibson_tests(landscape
    landscape/LandscapeTest.cpp)
gibson_tests(ui
    ui/DescribeTest.cpp
    ui/KeymapTest.cpp
    ui/ScreenMathTest.cpp
    ui/SelectionTest.cpp)
