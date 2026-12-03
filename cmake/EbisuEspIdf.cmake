# ebisu as an ESP-IDF component, which the root CMakeLists.txt includes when
# ESP-IDF processes it, in place of ebisu's own build: core, jkii, khc, kmqtt,
# kii and tio, the ports to ESP-IDF's FreeRTOS, lwIP and mbedTLS, the platform's
# sockets over lwIP's and mbedTLS's, and the DNS probe, with lwIP's name
# servers. Its options are the Kconfig's, which idf.py menuconfig shows under
# "ebisu", as ebisu's CMake build has them.
get_filename_component(_ebisu_root ${CMAKE_CURRENT_LIST_DIR}/.. ABSOLUTE)

file(GLOB _ebisu_srcs
    ${_ebisu_root}/core/src/*.c
    ${_ebisu_root}/jkii/src/*.c
    ${_ebisu_root}/khc/src/*.c
    ${_ebisu_root}/kmqtt/src/*.c
    ${_ebisu_root}/kii/*.c
    ${_ebisu_root}/tio/*.c)
list(APPEND _ebisu_srcs
    ${_ebisu_root}/platform/freertos/src/ebisu_freertos.c
    ${_ebisu_root}/platform/lwip/src/ebisu_lwip_tcp.c
    ${_ebisu_root}/platform/lwip/src/ebisu_lwip_dns.c
    ${_ebisu_root}/platform/mbedtls/src/ebisu_mbedtls.c
    ${_ebisu_root}/platform/platform_socket/src/ebisu_platform_socket.c
    ${_ebisu_root}/platform/dns_probe/src/ebisu_dns_probe.c)

idf_component_register(
    SRCS ${_ebisu_srcs}
    INCLUDE_DIRS
        ${_ebisu_root}/core/include
        ${_ebisu_root}/jkii/include
        ${_ebisu_root}/khc/include
        ${_ebisu_root}/kmqtt/include
        ${_ebisu_root}/kii/include
        ${_ebisu_root}/tio/include
        ${_ebisu_root}/platform/freertos/include
        ${_ebisu_root}/platform/lwip/include
        ${_ebisu_root}/platform/mbedtls/include
        ${_ebisu_root}/platform/platform_socket/include
        ${_ebisu_root}/platform/dns_probe/include
    PRIV_INCLUDE_DIRS
        ${_ebisu_root}/jkii/libs
        ${_ebisu_root}/khc/src
        ${_ebisu_root}/kmqtt/src
        ${_ebisu_root}/kii
        ${_ebisu_root}/tio
    # Their headers include FreeRTOS's, lwIP's and mbedTLS's.
    REQUIRES freertos lwip mbedtls)

# Not while ESP-IDF only collects the components' requirements, when nothing
# is built.
if(CMAKE_BUILD_EARLY_EXPANSION)
    return()
endif()

# ebisu_version.h, generated as ebisu's build does. The version comes from git
# in PROJECT_SOURCE_DIR, and the header goes under PROJECT_BINARY_DIR: the ESP-IDF
# project's here, whose version it would be, so ebisu's instead, in this
# directory only.
set(PROJECT_SOURCE_DIR ${_ebisu_root})
set(PROJECT_BINARY_DIR ${CMAKE_CURRENT_BINARY_DIR})
include(GNUInstallDirs)
include(${_ebisu_root}/version/EbisuVersion.cmake)
set_git_version_and_generate_header()
target_link_libraries(${COMPONENT_LIB} PUBLIC ebisu_version)

# ebisu_platform_socket_ports.h, as ebisu's build writes it: lwIP's sockets and
# mbedTLS's TLS.
set(EBISU_PLATFORM_TCP_MACRO LWIP)
set(EBISU_PLATFORM_TLS_MACRO MBEDTLS)
configure_file(${_ebisu_root}/platform/platform_socket/ebisu_platform_socket_ports.h.in
    ${CMAKE_CURRENT_BINARY_DIR}/platform_socket/include/ebisu_platform_socket_ports.h @ONLY)
target_include_directories(${COMPONENT_LIB} PUBLIC
    ${CMAKE_CURRENT_BINARY_DIR}/platform_socket/include)

# The Kconfig's options, defined as ebisu's CMake options define them: those
# that change only ebisu's code for ebisu alone, and EBISU_TLS_RESUME, which
# changes the mbedTLS port's types, for what uses it too.
if(NOT CONFIG_EBISU_LOG)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE EBISU_NO_LOG)
endif()
if(NOT CONFIG_EBISU_STRTOD)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE EBISU_NO_STRTOD)
endif()
if(NOT CONFIG_EBISU_SESSION)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE EBISU_NO_SESSION)
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    EBISU_DATE_CEILING_YEARS=${CONFIG_EBISU_DATE_CEILING_YEARS})
if(CONFIG_EBISU_TLS_RESUME)
    target_compile_definitions(${COMPONENT_LIB} PUBLIC EBISU_TLS_RESUME)
endif()
