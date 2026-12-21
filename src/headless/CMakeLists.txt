# Gibson with no screen: the sharing service, the system sampling and the
# control socket, on a GLib main loop. No GTK, GL or PipeWire. POSIX only.
gibson_package(headless
    SOURCES
        Control.cpp
        ControlServer.cpp
        Headless.cpp
        HeadlessCli.cpp
        JobList.cpp
        PeerLog.cpp
    DEPENDS
        gibson_share
        gibson_desk
        gibson_llm
        gibson_webhost
        gibson_config)

add_executable(gibson main.cpp)
target_compile_options(gibson PRIVATE -Wall -Wextra)
target_link_libraries(gibson PRIVATE gibson_headless)
set_target_properties(gibson PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
