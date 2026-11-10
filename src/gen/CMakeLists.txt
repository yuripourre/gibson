gibson_package(gen
    SOURCES
        GenCli.cpp
    DEPENDS
        gibson_share)

# Asks a paired computer to generate assets; no GTK.
add_executable(gibson-gen main.cpp)
target_compile_options(gibson-gen PRIVATE -Wall -Wextra)
target_link_libraries(gibson-gen PRIVATE gibson_gen)
set_target_properties(gibson-gen PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
