gibson_package(attach
    SOURCES
        AttachWire.cpp)

# The terminal end of a command running on another computer; no GTK.
if(WIN32)
    set(GIBSON_ATTACH_MAIN win/main.cpp)
else()
    set(GIBSON_ATTACH_MAIN main.cpp Stdio.cpp)
endif()
add_executable(gibson-attach ${GIBSON_ATTACH_MAIN})
target_compile_options(gibson-attach PRIVATE -Wall -Wextra)
target_link_libraries(gibson-attach PRIVATE gibson_attach)
if(WIN32)
    # The pipe client lives with the share library.
    target_link_libraries(gibson-attach PRIVATE gibson_share)
endif()
set_target_properties(gibson-attach PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
