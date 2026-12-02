# Ports: ebisu's abstractions implemented for one kind of system each, from
# what that system provides, so each is a library of its own, built where its
# dependencies are found. Static, and linking ebisu_core, which has what a port
# calls into and what its header includes.
if(UNIX)
    find_package(Threads)
    if(Threads_FOUND)
        add_library(ebisu_posix STATIC
            posix/src/ebisu_posix.c posix/src/ebisu_posix_tcp.c posix/src/ebisu_posix_dns.c)
        target_include_directories(ebisu_posix
            PUBLIC
                $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/posix/include>)
        target_link_libraries(ebisu_posix PUBLIC ebisu_core Threads::Threads)
        # nanosleep(), clock_gettime() and BSD sockets are POSIX, which -std=c99
        # hides: glibc declares them with _DEFAULT_SOURCE, and macOS keeps
        # declaring them unless something asks for strict POSIX.
        target_compile_definitions(ebisu_posix PRIVATE _DEFAULT_SOURCE)
        ebisu_configure_target(ebisu_posix)
        install(FILES posix/include/ebisu_posix.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
        # ebisu::posix in the CMake package.
        set_target_properties(ebisu_posix PROPERTIES EXPORT_NAME posix)
        install(TARGETS ebisu_posix EXPORT ebisu-targets
            ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
            INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
    endif()

    # Found is not enough: a 32-bit build on a 64-bit host finds the host's
    # OpenSSL, whose headers and libraries are for the other architecture.
    # A static OpenSSL also needs threads and the dynamic loader's library,
    # which FindOpenSSL leaves out of the libraries it names here, and, in the
    # CMake versions this project supports, can leave out of its targets too.
    find_package(OpenSSL)
    if(OPENSSL_FOUND)
        include(CheckCSourceCompiles)
        set(CMAKE_REQUIRED_INCLUDES ${OPENSSL_INCLUDE_DIR})
        set(CMAKE_REQUIRED_LIBRARIES ${OPENSSL_SSL_LIBRARY} ${OPENSSL_CRYPTO_LIBRARY}
            ${CMAKE_DL_LIBS} ${CMAKE_THREAD_LIBS_INIT})
        check_c_source_compiles(
            "#include <openssl/ssl.h>\nint main(void) { return SSL_library_init(); }"
            EBISU_OPENSSL_USABLE)
        unset(CMAKE_REQUIRED_INCLUDES)
        unset(CMAKE_REQUIRED_LIBRARIES)
    endif()
    if(OPENSSL_FOUND AND EBISU_OPENSSL_USABLE AND Threads_FOUND)
        add_library(ebisu_openssl STATIC openssl/src/ebisu_openssl.c)
        target_include_directories(ebisu_openssl
            PUBLIC
                $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/openssl/include>)
        # Threads for OpenSSL 1.0.2's locking, and with the dynamic loader's
        # library for a static OpenSSL, as above.
        target_link_libraries(ebisu_openssl
            PUBLIC ebisu_core OpenSSL::SSL OpenSSL::Crypto Threads::Threads ${CMAKE_DL_LIBS})
        # BSD sockets and hostent's h_addr are POSIX and BSD, which glibc
        # declares under -std=c99 only with _DEFAULT_SOURCE.
        target_compile_definitions(ebisu_openssl PRIVATE _DEFAULT_SOURCE)
        ebisu_configure_target(ebisu_openssl)
        install(FILES openssl/include/ebisu_openssl.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
        # ebisu::openssl in the CMake package.
        set_target_properties(ebisu_openssl PROPERTIES EXPORT_NAME openssl)
        install(TARGETS ebisu_openssl EXPORT ebisu-targets
            ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
            INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
    endif()
    # An HTTP client over libcurl, for kii and tio in place of khc, where
    # libcurl is.
    find_package(CURL)
    if(CURL_FOUND)
        add_library(ebisu_curl STATIC curl/src/ebisu_curl.c)
        target_include_directories(ebisu_curl
            PUBLIC
                $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/curl/include>)
        target_link_libraries(ebisu_curl PUBLIC ebisu_core CURL::libcurl)
        ebisu_configure_target(ebisu_curl)
        install(FILES curl/include/ebisu_curl.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
        set_target_properties(ebisu_curl PROPERTIES EXPORT_NAME curl)
        install(TARGETS ebisu_curl EXPORT ebisu-targets
            ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
            INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
    endif()
    # An MQTT client over libmosquitto, for kii and tio in place of kmqtt,
    # where libmosquitto is. CMake has no module for it, so its header and
    # library, as EBISU_MOSQUITTO_INCLUDE_DIR and EBISU_MOSQUITTO_LIBRARY
    # say where, if elsewhere.
    find_path(EBISU_MOSQUITTO_INCLUDE_DIR mosquitto.h)
    find_library(EBISU_MOSQUITTO_LIBRARY mosquitto)
    if(EBISU_MOSQUITTO_INCLUDE_DIR AND EBISU_MOSQUITTO_LIBRARY)
        add_library(ebisu_mosquitto STATIC mosquitto/src/ebisu_mosquitto.c)
        target_include_directories(ebisu_mosquitto
            PUBLIC
                $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/mosquitto/include>
                ${EBISU_MOSQUITTO_INCLUDE_DIR})
        target_link_libraries(ebisu_mosquitto PUBLIC ebisu_core ${EBISU_MOSQUITTO_LIBRARY})
        # clock_gettime() and strdup().
        target_compile_definitions(ebisu_mosquitto PRIVATE _DEFAULT_SOURCE)
        ebisu_configure_target(ebisu_mosquitto)
        install(FILES mosquitto/include/ebisu_mosquitto.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
        set_target_properties(ebisu_mosquitto PROPERTIES EXPORT_NAME mosquitto)
        install(TARGETS ebisu_mosquitto EXPORT ebisu-targets
            ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
            INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
    endif()
endif()

# The Windows ports: the system, a lock and plain TCP on the Win32 API and
# Winsock 2, and TLS over Winsock 2 with Schannel, with crypt32 to check the
# server's certificate, so they need nothing beyond what Windows provides.
if(WIN32)
    add_library(ebisu_win32 STATIC
        win32/src/ebisu_win32.c win32/src/ebisu_win32_tcp.c win32/src/ebisu_win32_dns.c)
    target_include_directories(ebisu_win32
        PUBLIC
            $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/win32/include>)
    # GetAdaptersAddresses() is iphlpapi's.
    target_link_libraries(ebisu_win32 PUBLIC ebisu_core ws2_32 iphlpapi)
    # Without it, windows.h pulls in winsock.h, the 1.1 API, which then
    # clashes with winsock2.h in what includes both.
    target_compile_definitions(ebisu_win32 PUBLIC WIN32_LEAN_AND_MEAN)
    ebisu_configure_target(ebisu_win32)
    install(FILES win32/include/ebisu_win32.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
    # ebisu::win32 in the CMake package.
    set_target_properties(ebisu_win32 PROPERTIES EXPORT_NAME win32)
    install(TARGETS ebisu_win32 EXPORT ebisu-targets
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})

    add_library(ebisu_schannel STATIC schannel/src/ebisu_schannel.c)
    target_include_directories(ebisu_schannel
        PUBLIC
            $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/schannel/include>)
    target_link_libraries(ebisu_schannel PUBLIC ebisu_core ws2_32 secur32 crypt32)
    target_compile_definitions(ebisu_schannel PUBLIC WIN32_LEAN_AND_MEAN)
    ebisu_configure_target(ebisu_schannel)
    install(FILES schannel/include/ebisu_schannel.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
    # ebisu::schannel in the CMake package.
    set_target_properties(ebisu_schannel PROPERTIES EXPORT_NAME schannel)
    install(TARGETS ebisu_schannel EXPORT ebisu-targets
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})

    # An HTTP client over WinHTTP, for kii and tio in place of khc.
    add_library(ebisu_winhttp STATIC winhttp/src/ebisu_winhttp.c)
    target_include_directories(ebisu_winhttp
        PUBLIC
            $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/winhttp/include>)
    target_link_libraries(ebisu_winhttp PUBLIC ebisu_core winhttp)
    target_compile_definitions(ebisu_winhttp PUBLIC WIN32_LEAN_AND_MEAN)
    ebisu_configure_target(ebisu_winhttp)
    install(FILES winhttp/include/ebisu_winhttp.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
    # ebisu::winhttp in the CMake package.
    set_target_properties(ebisu_winhttp PROPERTIES EXPORT_NAME winhttp)
    install(TARGETS ebisu_winhttp EXPORT ebisu-targets
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
endif()

# Loggers, for a system with a C library and sockets: to a stdio stream, to a
# file kept under a size, to syslog on POSIX, and to a syslog server over UDP,
# on POSIX and Windows alike.
# FreeRTOS, in an application's build that has FreeRTOS-Kernel's own target,
# freertos_kernel, as adding the kernel's directory makes it, before ebisu's:
# built with the application's FreeRTOSConfig.h, as the kernel is. Not
# installed, as the kernel isn't.
if(TARGET freertos_kernel)
    add_library(ebisu_freertos STATIC freertos/src/ebisu_freertos.c)
    target_include_directories(ebisu_freertos
        PUBLIC
            $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/freertos/include>)
    target_link_libraries(ebisu_freertos PUBLIC ebisu_core freertos_kernel)
    ebisu_configure_target(ebisu_freertos)
endif()

# FreeRTOS-Plus-TCP's socket and name servers, where the build has
# FreeRTOS-Plus-TCP's own target too, freertos_plus_tcp, as adding its
# directory makes it, with the application's FreeRTOSIPConfig.h. Not installed,
# as FreeRTOS-Plus-TCP isn't.
if(TARGET freertos_kernel AND TARGET freertos_plus_tcp)
    add_library(ebisu_freertos_tcp STATIC
        freertos/src/ebisu_freertos_tcp.c
        freertos/src/ebisu_freertos_tcp_dns.c)
    target_include_directories(ebisu_freertos_tcp
        PUBLIC
            $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/freertos/include>)
    # FreeRTOS-Plus-TCP's target doesn't pass the kernel's headers on.
    target_link_libraries(ebisu_freertos_tcp PUBLIC ebisu_core freertos_kernel freertos_plus_tcp)
    ebisu_configure_target(ebisu_freertos_tcp)
endif()

# lwIP's sockets, in an application's build that has lwIP's core target,
# lwipcore, as including lwIP's src/Filelists.cmake makes it from 2.1 on, with
# the include directories and definitions lwIP is built with, LWIP_INCLUDE_DIRS
# and LWIP_DEFINITIONS, as lwIP's own CMake takes them: the application's
# lwipopts.h, and its port's arch/cc.h, among them. Not installed, as lwIP
# isn't.
if(TARGET lwipcore)
    add_library(ebisu_lwip STATIC lwip/src/ebisu_lwip_tcp.c lwip/src/ebisu_lwip_dns.c)
    target_include_directories(ebisu_lwip
        PUBLIC
            $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/lwip/include>)
    # lwIP's headers, as its targets take them, privately: ebisu_lwip.h has
    # none of them.
    target_include_directories(ebisu_lwip SYSTEM PRIVATE ${LWIP_INCLUDE_DIRS})
    target_compile_definitions(ebisu_lwip PRIVATE ${LWIP_DEFINITIONS})
    target_link_libraries(ebisu_lwip PUBLIC ebisu_core lwipcore)
    ebisu_configure_target(ebisu_lwip)
endif()

# mbedTLS, 3.6 or 4.x: the application's, added before ebisu's, or one
# installed, as its CMake package finds it. Each names its library
# MbedTLS::mbedtls. mbedTLS 2, from 2.4, has no CMake package: the
# application's build names its libraries MbedTLS::mbedtls, as
# tests/mbedtls/install_mbedtls.sh writes a package that does. Not installed,
# as the application's isn't.
if(NOT TARGET MbedTLS::mbedtls)
    find_package(MbedTLS CONFIG QUIET)
endif()
if(TARGET MbedTLS::mbedtls)
    add_library(ebisu_mbedtls STATIC mbedtls/src/ebisu_mbedtls.c)
    target_include_directories(ebisu_mbedtls
        PUBLIC
            $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/mbedtls/include>)
    target_link_libraries(ebisu_mbedtls PUBLIC ebisu_core MbedTLS::mbedtls)
    # It changes the socket's layout, so whatever uses the port has it too.
    if(EBISU_TLS_RESUME)
        target_compile_definitions(ebisu_mbedtls PUBLIC EBISU_TLS_RESUME)
    endif()
    ebisu_configure_target(ebisu_mbedtls)
endif()

# PolarSSL 1.3, or mbedTLS 1.3, of its API: experimental. The application's,
# named PolarSSL::polarssl by its build, or one installed by
# tests/polarssl/install_polarssl.sh, which writes a CMake package that names
# it so, as PolarSSL has none. Not installed, as the application's isn't.
if(NOT TARGET PolarSSL::polarssl)
    find_package(PolarSSL CONFIG QUIET)
endif()
if(TARGET PolarSSL::polarssl)
    add_library(ebisu_polarssl STATIC polarssl/src/ebisu_polarssl.c)
    # As for the mbedTLS port: it changes the socket's layout.
    if(EBISU_TLS_RESUME)
        target_compile_definitions(ebisu_polarssl PUBLIC EBISU_TLS_RESUME)
    endif()
    target_include_directories(ebisu_polarssl
        PUBLIC
            $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/polarssl/include>)
    target_link_libraries(ebisu_polarssl PUBLIC ebisu_core PolarSSL::polarssl)
    ebisu_configure_target(ebisu_polarssl)
endif()

if(UNIX OR WIN32)
    set(loggers_srcs
        loggers/src/ebisu_loggers_format.c
        loggers/src/ebisu_loggers_time.c
        loggers/src/ebisu_file_logger.c
        loggers/src/ebisu_stdio_logger.c
        loggers/src/ebisu_syslog_udp_logger.c)
    if(UNIX)
        list(APPEND loggers_srcs loggers/src/ebisu_syslog_logger.c)
    endif()
    add_library(ebisu_loggers STATIC ${loggers_srcs})
    target_include_directories(ebisu_loggers
        PUBLIC
            $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/loggers/include>)
    target_link_libraries(ebisu_loggers PUBLIC ebisu_core)
    if(WIN32)
        target_link_libraries(ebisu_loggers PUBLIC ws2_32)
        target_compile_definitions(ebisu_loggers PRIVATE WIN32_LEAN_AND_MEAN)
    else()
        # Sockets, gethostname(), clock_gettime() and syslog() are POSIX, which
        # glibc declares under -std=c99 only with _DEFAULT_SOURCE.
        target_compile_definitions(ebisu_loggers PRIVATE _DEFAULT_SOURCE)
    endif()
    ebisu_configure_target(ebisu_loggers)
    install(FILES loggers/include/ebisu_loggers.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
    # ebisu::loggers in the CMake package.
    set_target_properties(ebisu_loggers PROPERTIES EXPORT_NAME loggers)
    install(TARGETS ebisu_loggers EXPORT ebisu-targets
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
endif()

# The DNS probe: whether the system's name servers answer, as an ebisu_dns_t
# of a port's, or of the application's, has them, and a socket that asks before
# another connects. It needs nothing of the system's itself.
add_library(ebisu_dns_probe STATIC dns_probe/src/ebisu_dns_probe.c)
target_include_directories(ebisu_dns_probe
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/dns_probe/include>)
target_link_libraries(ebisu_dns_probe PUBLIC ebisu_core)
ebisu_configure_target(ebisu_dns_probe)
install(FILES dns_probe/include/ebisu_dns_probe.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
# ebisu::dns_probe in the CMake package.
set_target_properties(ebisu_dns_probe PROPERTIES EXPORT_NAME dns_probe)
install(TARGETS ebisu_dns_probe EXPORT ebisu-targets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})

# The platform's sockets, plain TCP and TLS, of a TCP port and a TLS port
# picked here, set up from options: ebisu_platform_socket.h, for code that
# names no port. Each is one this build has: EBISU_PLATFORM_TCP, posix, win32,
# lwip or freertos_tcp, and EBISU_PLATFORM_TLS, openssl, schannel, mbedtls,
# polarssl or none. Left empty, the TCP port is the one built, if only one is,
# and the TLS port Schannel on Windows, or else the first built of OpenSSL,
# mbedTLS and PolarSSL, or none. Without a TCP port to pick, there is no
# library, and a message says why.
set(EBISU_PLATFORM_TCP "" CACHE STRING
    "The TCP port of ebisu_platform_socket: posix, win32, lwip or freertos_tcp, or empty for the one built")
set(EBISU_PLATFORM_TLS "" CACHE STRING
    "The TLS port of ebisu_platform_socket: openssl, schannel, mbedtls, polarssl or none, or empty for the one built")
set(platform_tcp "${EBISU_PLATFORM_TCP}")
if(NOT platform_tcp)
    set(built "")
    foreach(port posix win32 lwip freertos_tcp)
        if(TARGET ebisu_${port})
            list(APPEND built ${port})
        endif()
    endforeach()
    list(LENGTH built count)
    if(count EQUAL 1)
        set(platform_tcp ${built})
    elseif(count GREATER 1)
        message(STATUS "ebisu_platform_socket: not built: EBISU_PLATFORM_TCP picks one of ${built}")
    endif()
elseif(NOT TARGET ebisu_${platform_tcp})
    message(FATAL_ERROR "EBISU_PLATFORM_TCP is ${platform_tcp}, which this build hasn't")
endif()
set(platform_tls "${EBISU_PLATFORM_TLS}")
if(NOT platform_tls)
    set(platform_tls none)
    foreach(port schannel openssl mbedtls polarssl)
        if(TARGET ebisu_${port})
            set(platform_tls ${port})
            break()
        endif()
    endforeach()
elseif(NOT platform_tls STREQUAL "none" AND NOT TARGET ebisu_${platform_tls})
    message(FATAL_ERROR "EBISU_PLATFORM_TLS is ${platform_tls}, which this build hasn't")
endif()
if(platform_tcp)
    string(TOUPPER ${platform_tcp} EBISU_PLATFORM_TCP_MACRO)
    string(TOUPPER ${platform_tls} EBISU_PLATFORM_TLS_MACRO)
    configure_file(platform_socket/ebisu_platform_socket_ports.h.in
        ${CMAKE_CURRENT_BINARY_DIR}/platform_socket/include/ebisu_platform_socket_ports.h @ONLY)
    add_library(ebisu_platform_socket STATIC platform_socket/src/ebisu_platform_socket.c)
    target_include_directories(ebisu_platform_socket
        PUBLIC
            $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/platform_socket/include>
            $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}/platform_socket/include>)
    target_link_libraries(ebisu_platform_socket PUBLIC ebisu_core ebisu_${platform_tcp})
    if(platform_tcp STREQUAL "lwip")
        # lwIP's headers, as its targets take them, for its options, which
        # say what the lwIP port takes: unlike ebisu_lwip.h, the platform's
        # header reads them.
        target_include_directories(ebisu_platform_socket SYSTEM PUBLIC ${LWIP_INCLUDE_DIRS})
        target_compile_definitions(ebisu_platform_socket PUBLIC ${LWIP_DEFINITIONS})
    endif()
    if(NOT platform_tls STREQUAL "none")
        target_link_libraries(ebisu_platform_socket PUBLIC ebisu_${platform_tls})
    endif()
    ebisu_configure_target(ebisu_platform_socket)
    message(STATUS "ebisu_platform_socket: ${platform_tcp} and ${platform_tls}")
    # Installed with its ports, where they are: those of POSIX and Windows.
    set(installed posix win32 openssl schannel none)
    if(platform_tcp IN_LIST installed AND platform_tls IN_LIST installed)
        install(FILES platform_socket/include/ebisu_platform_socket.h
            ${CMAKE_CURRENT_BINARY_DIR}/platform_socket/include/ebisu_platform_socket_ports.h
            DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
        # ebisu::platform_socket in the CMake package.
        set_target_properties(ebisu_platform_socket PROPERTIES EXPORT_NAME platform_socket)
        install(TARGETS ebisu_platform_socket EXPORT ebisu-targets
            ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
            INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
        # And ebisu-platform-socket in pkg-config, which requires its ports':
        # cmake/EbisuPackage.cmake writes it.
        set(requires ebisu-core ebisu-${platform_tcp})
        if(NOT platform_tls STREQUAL "none")
            list(APPEND requires ebisu-${platform_tls})
        endif()
        set_property(GLOBAL PROPERTY ebisu_platform_socket_requires "${requires}")
    endif()
endif()
