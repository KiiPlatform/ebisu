# Tests against a live Kii application. They need credentials, they are slow,
# and they are not fully deterministic -- hence the separate `large` label, so
# `ctest -L small` stays clean and quick.

# APP_ID and DEFAULT_SITE are stringified by tests/large_test/test_env.h.
#
# Passing credentials as -D bakes them into the binary and puts them on the
# compiler command line, where `ps` can see them. Reading them from the
# environment at run time would be better, but that is a change to the test
# sources rather than to the build.
set(large_test_defines
    _APP_ID=${EBISU_APP_ID}
    _DEFAULT_SITE=${EBISU_DEFAULT_SITE})

option(EBISU_PLAIN_HTTP "Use unencrypted HTTP in the large tests" OFF)
if(EBISU_PLAIN_HTTP)
    list(APPEND large_test_defines PLAIN_HTTP)
endif()

# The dump holds tokens and passwords: never turn it on where the output is
# kept, as in CI, whose logs are public.
option(EBISU_SOCKET_LOG "Dump socket traffic during the large tests" OFF)
if(EBISU_SOCKET_LOG)
    list(APPEND large_test_defines SOCKET_LOG)
endif()

# As the libraries are built, for the tests to leave out what the build does:
# a project that adds ebisu as a subdirectory doesn't get its definitions.
if(NOT EBISU_SESSION)
    list(APPEND large_test_defines EBISU_NO_SESSION)
endif()

# Shared by both large suites: the sockets, with TLS and, for
# EBISU_PLAIN_HTTP, without. platform's OpenSSL port, except on Windows, where
# they are its Schannel port, over Winsock and Schannel, so that the port's TLS
# runs against the live server too, and on a board, whose project, adding this
# directory, has them in a target of its own, ebisu_ltest_board, with its
# ltest_board.h, as tests/freertos_large does.
#
# kii/mqtt_test.cpp connects to the MQTT broker through the platform's socket,
# which times out its receives as the push task needs: ebisu_platform_socket's,
# of the ports this build picks, platform's Schannel port on Windows, its
# OpenSSL port elsewhere, or the board's. secure_socket.cpp gives the suites
# its socket callbacks.
if(NOT TARGET ebisu_platform_socket)
    message(FATAL_ERROR "The large tests need ebisu_platform_socket: see EBISU_PLATFORM_TCP")
endif()
set(large_test_common ${CMAKE_CURRENT_SOURCE_DIR}/secure_socket.cpp)
set(large_test_socket_libs ebisu_platform_socket)
if(TARGET ebisu_ltest_board)
    list(APPEND large_test_socket_libs ebisu_ltest_board)
endif()
set(large_test_socket_includes ${PROJECT_SOURCE_DIR}/kii/include)

ebisu_add_test_suite(large_test_khc
    LABEL large
    WORKING_DIR ${CMAKE_CURRENT_SOURCE_DIR}/khc
    SOURCES
        khc/get_test.cpp
        khc/post_error_test.cpp
        khc/post_test.cpp
        ${large_test_common}
    # kii's objects too: the sample socket callbacks check the server's
    # certificate at an ebisu_clock_t's time.
    LINK ${EBISU_KII_OBJS} ${large_test_socket_libs} Threads::Threads
    INCLUDES
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/khc
        ${PROJECT_SOURCE_DIR}/khc/src
        ${large_test_socket_includes}
    DEFINES ${large_test_defines})

# Sessions are tested where the libraries have them, -DEBISU_SESSION=OFF
# leaving them out, and with them tio, whose test runs on one.
set(large_test_kii_session "")
if(EBISU_SESSION)
    set(large_test_kii_session kii/session_test.cpp)
endif()

ebisu_add_test_suite(large_test_kii
    LABEL large
    WORKING_DIR ${CMAKE_CURRENT_SOURCE_DIR}/kii
    SOURCES
        kii/api_call_test.cpp
        kii/mqtt_test.cpp
        kii/object_test.cpp
        kii/push_test.cpp
        kii/server_code_test.cpp
        ${large_test_kii_session}
        kii/thing_test.cpp
        kii/ti_test.cpp
        ${large_test_common}
    LINK ${EBISU_KII_OBJS} ${large_test_socket_libs} Threads::Threads
    INCLUDES
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/kii
        ${PROJECT_SOURCE_DIR}/khc/include
        ${PROJECT_SOURCE_DIR}/jkii/include
        ${large_test_socket_includes}
    DEFINES ${large_test_defines})

# tio end to end: the handler and the updater against the live application,
# with a user owning the thing. The test sets the application up as its admin,
# from CLIENT_ID and CLIENT_SECRET in the environment at run time.
if(EBISU_SESSION)
    ebisu_add_test_suite(large_test_tio
        LABEL large
        WORKING_DIR ${CMAKE_CURRENT_SOURCE_DIR}/tio
        SOURCES
            tio/tio_test.cpp
            ${large_test_common}
        LINK ${EBISU_TIO_OBJS} ${large_test_socket_libs} Threads::Threads
        INCLUDES
            ${CMAKE_CURRENT_SOURCE_DIR}
            ${CMAKE_CURRENT_SOURCE_DIR}/kii
            ${PROJECT_SOURCE_DIR}/khc/include
            ${PROJECT_SOURCE_DIR}/jkii/include
            ${PROJECT_SOURCE_DIR}/tio/include
            ${large_test_socket_includes}
        DEFINES ${large_test_defines})
endif()
