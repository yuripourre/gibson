gibson_package(exec
    SOURCES
        ExecCli.cpp
    DEPENDS
        gibson_gen)

# Runs a command on a paired computer from a terminal; no GTK. Not on Windows
# (it needs a tty and POSIX signals).
if(NOT WIN32)
    add_executable(gibson-exec main.cpp)
    target_compile_options(gibson-exec PRIVATE -Wall -Wextra)
    target_link_libraries(gibson-exec PRIVATE gibson_exec)
    set_target_properties(gibson-exec PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
endif()
