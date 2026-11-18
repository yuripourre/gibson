gibson_package(gen
    SOURCES
        GenCli.cpp
    DEPENDS
        gibson_share)

# Asks a paired computer to generate assets; no GTK.
# `supervise` is the Windows stand-in for the /bin/sh job supervisor.
if(WIN32)
    set(GIBSON_GEN_SUPERVISE Supervise.cpp)
else()
    set(GIBSON_GEN_SUPERVISE)
endif()
add_executable(gibson-gen main.cpp ${GIBSON_GEN_SUPERVISE})
target_compile_options(gibson-gen PRIVATE -Wall -Wextra)
target_link_libraries(gibson-gen PRIVATE gibson_gen)
set_target_properties(gibson-gen PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
