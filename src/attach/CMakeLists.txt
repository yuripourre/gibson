gibson_package(attach
    SOURCES
        AttachWire.cpp)

# The terminal end of a command running on another computer; no GTK.
add_executable(gibson-attach main.cpp)
target_compile_options(gibson-attach PRIVATE -Wall -Wextra)
target_link_libraries(gibson-attach PRIVATE gibson_attach)
set_target_properties(gibson-attach PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
