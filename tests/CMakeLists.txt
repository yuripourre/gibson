include(GoogleTest)

# One test program per package, linking that package (and, with USES,
# packages its tests borrow from, such as the built-in formats):
#
#   gibson_tests(<package> <test files...> [USES <targets...>])
function(gibson_tests package)
    cmake_parse_arguments(TESTS "" "" "USES" ${ARGN})
    add_executable(gibson_${package}_tests ${TESTS_UNPARSED_ARGUMENTS})
    target_compile_options(gibson_${package}_tests PRIVATE -Wall -Wextra)
    target_include_directories(gibson_${package}_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/support)
    target_link_libraries(gibson_${package}_tests PRIVATE gibson_${package} ${TESTS_USES} GTest::gtest_main)
    gtest_discover_tests(gibson_${package}_tests)
endfunction()

gibson_tests(util
    util/FormatTest.cpp
    util/MathTest.cpp
    util/TextTest.cpp
    util/UrisTest.cpp
    util/ExePathTest.cpp
    util/JsonTest.cpp
    util/WinQuoteTest.cpp)
if(NOT GIBSON_HEADLESS)
    gibson_tests(desktop
        desktop/BackoffTest.cpp
        desktop/LauncherConfigTest.cpp)
endif()
gibson_tests(model
    model/FormatRegistryTest.cpp
    model/ShapeTest.cpp
    model/ThemeTest.cpp)
if(NOT GIBSON_HEADLESS)
    gibson_tests(meshes
        meshes/MeshesTest.cpp)
    gibson_tests(formats
        formats/BuiltinFormatsTest.cpp
        formats/MatchersTest.cpp
        formats/ModelsTest.cpp
        formats/ViewsTest.cpp)
endif()
if(NOT WIN32 AND NOT GIBSON_HEADLESS)
    gibson_tests(web
        web/HttpTest.cpp
        web/QrTest.cpp
        web/TmuxTest.cpp
        web/WebAuthTest.cpp
        web/WebSocketTest.cpp
        web/WebServerTest.cpp
        web/WebStreamTest.cpp
        web/WebWindowFeedTest.cpp
        USES gibson_share)
endif()
gibson_tests(system
    system/AdvanceTest.cpp
    system/CgroupParsersTest.cpp
    system/CommandLaunchTest.cpp
    system/CpuParsersTest.cpp
    system/DiskParsersTest.cpp
    system/MemoryParsersTest.cpp
    system/NetParsersTest.cpp
    system/ProcessParsersTest.cpp
    system/ProbesTest.cpp
    system/ServiceCatalogTest.cpp
    system/StocksTest.cpp
    system/ServicesTest.cpp
    system/VideoParsersTest.cpp
    system/WindowRulesTest.cpp
    system/PlatformTest.cpp)
if(NOT GIBSON_HEADLESS)
    set(GIBSON_WORLD_TESTS
        world/ThumbnailsTest.cpp
        world/FileSystemTest.cpp
        world/ModelStoreTest.cpp
        world/NavigationTest.cpp
        world/ObjectKindsTest.cpp
        world/ReceivedPathTest.cpp
        world/WorldEntriesTest.cpp
        world/WorldPlacementTest.cpp
        world/WorldTest.cpp)
    if(NOT WIN32)
        list(APPEND GIBSON_WORLD_TESTS world/EntryReaderTest.cpp world/UntrustedTest.cpp)
    endif()
    gibson_tests(world ${GIBSON_WORLD_TESTS} USES gibson_formats)
endif()
gibson_tests(config
    config/ConfigTest.cpp)
gibson_tests(attach
    attach/AttachWireTest.cpp)
set(GIBSON_SHARE_TESTS
    share/GenSlotsTest.cpp
    share/HostProbeTest.cpp
    share/ShowTest.cpp
    share/WireTest.cpp
    share/NamesTest.cpp
    share/NeighbourParsersTest.cpp
    share/DeviceRiskTest.cpp
    share/DeviceInfoTest.cpp
    share/ExposureCheckTest.cpp
    share/SecurityChecksTest.cpp
    share/DeviceIconsTest.cpp
    share/DeviceInventoryTest.cpp
    share/PeerTableTest.cpp
    share/PlatformTest.cpp
    share/PluginTest.cpp
    share/PromptThrottleTest.cpp
    share/ProtocolTest.cpp
    share/RemoteExecTest.cpp
    share/SelfStatsTest.cpp
    share/UpdateCommandsTest.cpp
    share/UpdateInboxTest.cpp
    share/TlsTest.cpp)
if(NOT WIN32)
    list(APPEND GIBSON_SHARE_TESTS
        share/GenerationTest.cpp
        share/LocalApiTest.cpp
        share/ServiceTest.cpp
        share/ShareFsTest.cpp)
endif()
gibson_tests(share ${GIBSON_SHARE_TESTS})
gibson_tests(gen
    gen/GenCliTest.cpp)
gibson_tests(exec
    exec/ExecCliTest.cpp)
# scripts/gen-dispatch, setup-generate, gibson-run and gibson-update (jobs from paired computers) are Python.
find_package(Python3 COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
    add_test(NAME gen_dispatch COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/gen/gen_dispatch_test.py)
    add_test(NAME setup_generate COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/gen/setup_generate_test.py)
    add_test(NAME gibson_update COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/gen/gibson_update_test.py)
endif()
# The window, the scene and the landscape are not built without a display.
if(NOT GIBSON_HEADLESS)
    gibson_tests(render
        render/CameraPartsTest.cpp
        render/CaptureScheduleTest.cpp
        render/CameraTest.cpp
        render/CullingTest.cpp
        render/GeometryTest.cpp
        render/GlBatchTest.cpp
        render/LayoutTest.cpp
        render/ModelPassTest.cpp
        render/NeonPassesTest.cpp
        render/ScenePartsTest.cpp
        render/SceneTest.cpp
        render/WindowFrameTest.cpp
        USES gibson_formats)
    gibson_tests(landscape
        landscape/ClaudeLampsTest.cpp
        landscape/FigureWalkTest.cpp
        landscape/LandscapePiecesTest.cpp
        landscape/LandscapeTest.cpp
        landscape/PartsTest.cpp
        landscape/PeersPartTest.cpp
        landscape/ServicesTest.cpp
        landscape/StationLayoutTest.cpp
        landscape/WorkersRenderTest.cpp
        landscape/WorkersTest.cpp)
    # The models Gibson ships, checked as they are.
    target_compile_definitions(gibson_landscape_tests PRIVATE GIBSON_DATA_DIR="${PROJECT_SOURCE_DIR}/data")
    gibson_tests(ui
        ui/ActionRegistryTest.cpp
        ui/AppIconsTest.cpp
        ui/DescribeTest.cpp
        ui/DropTargetTest.cpp
        ui/HostSetupTest.cpp
        ui/InputAndPlacesTest.cpp
        ui/KeymapTest.cpp
        ui/MenusTest.cpp
        ui/NavigationStackTest.cpp
        ui/PeerDirectoryTest.cpp
        ui/ObjectKindUiTest.cpp
        ui/ScreenMathTest.cpp
        ui/ShareUriTest.cpp
        ui/ShowPreviewTest.cpp
        ui/ShellBridgeTest.cpp
        ui/SelectionTest.cpp
        USES gibson_formats)
endif()
if(NOT WIN32)
    gibson_tests(headless
        headless/ControlTest.cpp
        headless/HeadlessCliTest.cpp
        headless/PairQueueTest.cpp
        headless/PeerLogTest.cpp)
endif()
