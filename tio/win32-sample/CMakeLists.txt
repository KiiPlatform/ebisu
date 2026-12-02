# The linux sample on the Win32 API, with platform's Windows ports: the system
# and a lock of ebisu_win32, and the platform's sockets, of the ports the build
# picks, Winsock 2 with Schannel for TLS on Windows, so it needs nothing beyond
# what Windows itself provides.

add_executable(win32app example.c)

target_include_directories(win32app PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(win32app PRIVATE ebisu_platform_socket ebisu_win32 ebisu_loggers tio khc kmqtt)
# gnu11 without -pedantic, like the linux sample: an application, built against
# the Windows headers, which use Microsoft extensions such as nameless unions.
# mingw-w64's headers mark those so that -pedantic lets them pass, and with
# them this code compiles as -std=c99 -pedantic-errors too, but the Windows
# SDK's headers do not.
ebisu_configure_target(win32app C_STANDARD 11)

# The sample reads state.json from the directory it runs in, so put one next
# to it, and the DLLs too, where Windows looks for them first: tio's and those
# of the libraries below it. After each build, to the directory the program
# is in, which for Visual Studio's generators is the configuration's, such as
# Debug, below this one.
add_custom_command(TARGET win32app POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_CURRENT_SOURCE_DIR}/state.json $<TARGET_FILE_DIR:win32app>
    VERBATIM)
get_target_property(tio_type tio TYPE)
if(tio_type STREQUAL "SHARED_LIBRARY")
    add_custom_command(TARGET win32app POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:tio> $<TARGET_FILE:kii> $<TARGET_FILE:khc> $<TARGET_FILE:kmqtt>
            $<TARGET_FILE:jkii> $<TARGET_FILE:ebisu_core>
            $<TARGET_FILE_DIR:win32app>
        VERBATIM)
endif()
