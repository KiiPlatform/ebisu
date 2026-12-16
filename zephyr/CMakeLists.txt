# ebisu as a Zephyr module, with CONFIG_EBISU: core, jkii, khc, kmqtt, kii and
# tio, the Zephyr port, the mbedTLS port over Zephyr's mbedTLS, the HTTP and
# MQTT clients over Zephyr's, the platform's sockets and the DNS probe, as
# zephyr/Kconfig picks them. Built into a library of Zephyr's, with Zephyr's
# compiler and flags, as Zephyr builds its own: ebisu's own CMake build isn't
# used. The options are the Kconfig's, defined as ebisu's CMake options define
# them.
if(NOT CONFIG_EBISU)
    return()
endif()

get_filename_component(_ebisu_root ${CMAKE_CURRENT_LIST_DIR}/.. ABSOLUTE)

zephyr_library_named(ebisu)

file(GLOB _ebisu_srcs
    ${_ebisu_root}/core/src/*.c
    ${_ebisu_root}/jkii/src/*.c
    ${_ebisu_root}/kii/*.c
    ${_ebisu_root}/tio/*.c)
if(CONFIG_EBISU_KHC)
    file(GLOB _ebisu_khc_srcs ${_ebisu_root}/khc/src/*.c)
    list(APPEND _ebisu_srcs ${_ebisu_khc_srcs})
endif()
if(CONFIG_EBISU_KMQTT)
    file(GLOB _ebisu_kmqtt_srcs ${_ebisu_root}/kmqtt/src/*.c)
    list(APPEND _ebisu_srcs ${_ebisu_kmqtt_srcs})
endif()
list(APPEND _ebisu_srcs
    ${_ebisu_root}/platform/zephyr/src/ebisu_zephyr.c
    ${_ebisu_root}/platform/zephyr/src/ebisu_zephyr_tcp.c
    ${_ebisu_root}/platform/zephyr/src/ebisu_zephyr_tls.c
    ${_ebisu_root}/platform/zephyr/src/ebisu_zephyr_dns.c
    ${_ebisu_root}/platform/platform_socket/src/ebisu_platform_socket.c
    ${_ebisu_root}/platform/dns_probe/src/ebisu_dns_probe.c)
if(CONFIG_EBISU_ZEPHYR_HTTP)
    list(APPEND _ebisu_srcs ${_ebisu_root}/platform/zephyr/src/ebisu_zephyr_http.c)
endif()
if(CONFIG_EBISU_ZEPHYR_MQTT)
    list(APPEND _ebisu_srcs ${_ebisu_root}/platform/zephyr/src/ebisu_zephyr_mqtt.c)
endif()
if(CONFIG_EBISU_MBEDTLS)
    list(APPEND _ebisu_srcs ${_ebisu_root}/platform/mbedtls/src/ebisu_mbedtls.c)
    zephyr_include_directories(${_ebisu_root}/platform/mbedtls/include)
    zephyr_library_link_libraries(mbedTLS)
endif()
zephyr_library_sources(${_ebisu_srcs})

zephyr_include_directories(
    ${_ebisu_root}/core/include
    ${_ebisu_root}/jkii/include
    ${_ebisu_root}/khc/include
    ${_ebisu_root}/kmqtt/include
    ${_ebisu_root}/kii/include
    ${_ebisu_root}/tio/include
    ${_ebisu_root}/platform/zephyr/include
    ${_ebisu_root}/platform/platform_socket/include
    ${_ebisu_root}/platform/dns_probe/include
    ${CMAKE_CURRENT_BINARY_DIR}/platform_socket/include)
zephyr_library_include_directories(
    ${_ebisu_root}/jkii/libs
    ${_ebisu_root}/khc/src
    ${_ebisu_root}/kmqtt/src
    ${_ebisu_root}/kii
    ${_ebisu_root}/tio)
# The verify callback reads mbedTLS's certificates, which Zephyr's TLS sockets
# hand it: mbedTLS's headers, and its configuration's.
if(CONFIG_MBEDTLS)
    zephyr_library_link_libraries(mbedTLS)
endif()

# ebisu_version.h, generated as ebisu's build does. The version comes from git
# in PROJECT_SOURCE_DIR, and the header goes under PROJECT_BINARY_DIR: the
# application's here, whose version it would be, so ebisu's instead, in this
# directory only.
set(PROJECT_SOURCE_DIR ${_ebisu_root})
set(PROJECT_BINARY_DIR ${CMAKE_CURRENT_BINARY_DIR})
include(GNUInstallDirs)
include(${_ebisu_root}/version/EbisuVersion.cmake)
set_git_version_and_generate_header()
zephyr_include_directories(${CMAKE_CURRENT_BINARY_DIR}/generated)

# ebisu_platform_socket_ports.h, as ebisu's build writes it: Zephyr's sockets,
# and TLS of Zephyr's TLS sockets, of the mbedTLS port, or none, as the
# Kconfig picks it.
set(EBISU_PLATFORM_TCP_MACRO ZEPHYR)
if(CONFIG_EBISU_PLATFORM_TLS_MBEDTLS)
    set(EBISU_PLATFORM_TLS_MACRO MBEDTLS)
elseif(CONFIG_EBISU_PLATFORM_TLS_ZEPHYR)
    set(EBISU_PLATFORM_TLS_MACRO ZEPHYR)
else()
    set(EBISU_PLATFORM_TLS_MACRO NONE)
endif()
configure_file(${_ebisu_root}/platform/platform_socket/ebisu_platform_socket_ports.h.in
    ${CMAKE_CURRENT_BINARY_DIR}/platform_socket/include/ebisu_platform_socket_ports.h @ONLY)

# The Kconfig's options, defined as ebisu's CMake options define them: those
# that change only ebisu's code for ebisu alone, and EBISU_TLS_RESUME, which
# changes the mbedTLS port's types, for what uses it too.
if(NOT CONFIG_EBISU_LOG)
    zephyr_library_compile_definitions(EBISU_NO_LOG)
endif()
if(NOT CONFIG_EBISU_STRTOD)
    zephyr_library_compile_definitions(EBISU_NO_STRTOD)
endif()
if(NOT CONFIG_EBISU_SESSION)
    zephyr_library_compile_definitions(EBISU_NO_SESSION)
endif()
zephyr_library_compile_definitions(EBISU_DATE_CEILING_YEARS=${CONFIG_EBISU_DATE_CEILING_YEARS})
if(CONFIG_EBISU_TLS_RESUME)
    zephyr_compile_definitions(EBISU_TLS_RESUME)
endif()
