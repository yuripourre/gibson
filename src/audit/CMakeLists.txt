# gibson-audit: the network exposure audit from a terminal (no GTK). Not on
# Windows for now; the desktop's Audit Network for Exposure covers it there.
if(NOT WIN32)
    add_executable(gibson-audit main.cpp)
    target_compile_options(gibson-audit PRIVATE -Wall -Wextra)
    target_link_libraries(gibson-audit PRIVATE gibson_share)
    set_target_properties(gibson-audit PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
endif()
