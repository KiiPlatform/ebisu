# ebisu's large tests, the suites tests/large_test defines, each built as a
# firmware for the MPS2 AN385 board QEMU emulates, a Cortex-M3 with a LAN9118
# Ethernet controller, which runs the suite in a FreeRTOS task against the live
# Kii application, over platform's mbedTLS port and its FreeRTOS-Plus-TCP
# socket, or its lwIP socket. CTest runs each in QEMU, whose user-mode
# networking takes it to the Internet. FreeRTOS, FreeRTOS-Plus-TCP and mbedTLS
# are built as the FreeRTOS sample builds them; lwIP and mbedTLS 2.4.0 as
# Realtek's SDKs for AmebaZ and AmebaZ2 configure them; and ebisu with its own
# CMake. See README.md.
cmake_minimum_required(VERSION 3.24)

# The board, its toolchain, the kernel's and FreeRTOS-Plus-TCP's releases, and
# what runs a suite, as the tests' other firmwares have them.
include(${CMAKE_CURRENT_LIST_DIR}/../freertos_common/firmware.cmake)
set(sample ${ebisu_root}/tio/freertos-sample)
# mbedTLS's handshakes are slow enough under QEMU unoptimized.
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

project(ebisu_freertos_large_test C CXX)

# The application, as the host's large tests have it: its ID and site, built
# in, and its admin's credentials, CLIENT_ID and CLIENT_SECRET, which the
# firmware reads from a file on the host when it starts.
set(EBISU_APP_ID "$ENV{APP_ID}" CACHE STRING "Kii application ID used by the large tests")
set(EBISU_DEFAULT_SITE "$ENV{DEFAULT_SITE}" CACHE STRING "Kii site used by the large tests")
set(EBISU_LTEST_ENV_FILE "" CACHE FILEPATH
    "A file of the host's whose lines, NAME=value, the firmware sets in its environment: CLIENT_ID, CLIENT_SECRET and CI")
if(NOT EBISU_APP_ID OR NOT EBISU_DEFAULT_SITE)
    message(FATAL_ERROR
        "Set APP_ID and DEFAULT_SITE in the environment, or -DEBISU_APP_ID=... -DEBISU_DEFAULT_SITE=...")
endif()

# The kernel, and the network and TLS: FreeRTOS-Plus-TCP and mbedTLS 3.6.7, as
# the FreeRTOS sample has them, on the latest kernel; or lwIP and mbedTLS
# 2.4.0, as the SDKs configure them, on the kernel each ships: lwIP 1.4.1 on
# V8.1.2, the AmebaZ's, and lwIP 2.0.2 on V10.0.1, the AmebaZ2's.
set(EBISU_LTEST_KERNEL V11.3.3 CACHE STRING
    "The FreeRTOS kernel: V11.3.3, or, with lwIP, V8.1.2 or V10.0.1")
set(EBISU_LTEST_LWIP "" CACHE STRING
    "lwIP, 1.4.1 or 2.0.2, with mbedTLS 2.4.0, or none, for FreeRTOS-Plus-TCP and mbedTLS 3.6.7")
# With lwIP, the TLS: mbedTLS 2.4.0, or PolarSSL 1.3.8, as the SDK for AmebaZ
# configures it, over platform's PolarSSL port, experimental.
set(EBISU_LTEST_TLS mbedtls CACHE STRING "With lwIP, mbedtls or polarssl")
if(NOT EBISU_LTEST_TLS MATCHES "^(mbedtls|polarssl)$")
    message(FATAL_ERROR "No such TLS to test with: ${EBISU_LTEST_TLS}")
endif()
if(EBISU_LTEST_TLS STREQUAL "polarssl" AND NOT EBISU_LTEST_LWIP)
    message(FATAL_ERROR "PolarSSL is tested with lwIP alone")
endif()
if(NOT DEFINED ebisu_kernel_sha256_${EBISU_LTEST_KERNEL})
    message(FATAL_ERROR "No such kernel to test with: ${EBISU_LTEST_KERNEL}")
endif()
string(REGEX MATCH "^V([0-9]+)\\." major ${EBISU_LTEST_KERNEL})
set(major ${CMAKE_MATCH_1})
if(NOT EBISU_LTEST_LWIP AND major LESS 11)
    message(FATAL_ERROR "FreeRTOS-Plus-TCP is tested with V11.3.3 alone")
endif()

# For --gc-sections, which leaves out what nothing uses.
add_compile_options(-ffunction-sections -fdata-sections)

# The kernel, from freertos_common/kernel.cmake, with heap_3: pvPortMalloc() is the C
# library's malloc(), which mbedTLS and the tests' C++ allocate with too.
add_library(freertos_config INTERFACE)
target_include_directories(freertos_config SYSTEM INTERFACE config)
target_compile_definitions(freertos_config INTERFACE TEST_KERNEL_MAJOR=${major})
set(FREERTOS_HEAP 3)
ebisu_test_freertos_kernel(${EBISU_LTEST_KERNEL})

include(FetchContent)
# FreeRTOS-Plus-TCP, for its stack, or for the driver of the board's LAN9118
# alone, which it ships, and mbedTLS: their releases, checked against their
# hashes. mbedTLS 2's tag's archive, which came before its releases had
# archives of their own. ebisu_fetch_declare() is firmware.cmake's.
ebisu_test_freertos_plus_tcp(V4.4.2 SOURCE_SUBDIR not-built)
if(EBISU_LTEST_TLS STREQUAL "polarssl")
    # PolarSSL's tag's archive, in mbedTLS's repository.
    ebisu_fetch_declare(polarssl
        URL https://github.com/Mbed-TLS/mbedtls/archive/refs/tags/polarssl-1.3.8.tar.gz
        URL_HASH SHA256=3e96a8a1c54be98e0d74ebc39f4926f432f5c6e83cc8941a6571a537bc0a62af
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
        SOURCE_SUBDIR not-built)
elseif(EBISU_LTEST_LWIP)
    ebisu_fetch_declare(mbedtls
        URL https://github.com/Mbed-TLS/mbedtls/archive/refs/tags/mbedtls-2.4.0.tar.gz
        URL_HASH SHA256=9a1730ce07848d61ba2c2739566a3f61941f648bf626391afa93d1cd659d491b
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
        SOURCE_SUBDIR not-built)
    set(mbedtls_config ${CMAKE_CURRENT_SOURCE_DIR}/lwip/mbedtls_config.h)
else()
    ebisu_fetch_declare(mbedtls
        URL https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-3.6.7/mbedtls-3.6.7.tar.bz2
        URL_HASH SHA256=a7e8bcbec0e6f761b4af24f25677626b35f762f68eef79c08677a363212d11f6
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
        SOURCE_SUBDIR not-built)
    set(mbedtls_config ${sample}/config/sample_mbedtls_config.h)
endif()
if(EBISU_LTEST_TLS STREQUAL "polarssl")
    FetchContent_MakeAvailable(freertos_plus_tcp polarssl)
else()
    FetchContent_MakeAvailable(freertos_plus_tcp mbedtls)
endif()
set(tcp ${freertos_plus_tcp_SOURCE_DIR}/source)
set(tcp_driver ${tcp}/portable/NetworkInterface/MPS2_AN385)

if(EBISU_LTEST_LWIP)
    # lwIP, from lwip.cmake, with the tests' port to FreeRTOS and options,
    # lwip/port/, and the board's interface over the driver.
    include(${ebisu_root}/tests/lwip/lwip.cmake)
    ebisu_test_lwip(${EBISU_LTEST_LWIP})
    set(LWIP_INCLUDE_DIRS ${LWIP_DIR}/src/include ${CMAKE_CURRENT_SOURCE_DIR}/lwip/port)
    if(ebisu_test_lwip_1)
        list(APPEND LWIP_INCLUDE_DIRS ${LWIP_DIR}/src/include/ipv4)
    endif()
    set(LWIP_DEFINITIONS TEST_LWIP_1=${ebisu_test_lwip_1})
    ebisu_test_lwipcore()
    target_sources(lwipcore PRIVATE lwip/port/sys_arch.c)
    target_link_libraries(lwipcore PUBLIC freertos_kernel)
    add_library(lan9118 STATIC lwip/lan9118_netif.c ${tcp_driver}/ether_lan9118/smsc9220_eth_drv.c)
    target_include_directories(lan9118 PRIVATE ${board} lwip)
    target_include_directories(lan9118 SYSTEM PRIVATE ${LWIP_INCLUDE_DIRS} ${tcp_driver}/ether_lan9118)
    target_compile_definitions(lan9118 PRIVATE ${LWIP_DEFINITIONS})
    target_link_libraries(lan9118 PUBLIC lwipcore)
    set(net_libs ebisu_lwip lan9118 lwipcore)
else()
    # The TCP/IP stack, with the board's Ethernet driver.
    file(GLOB tcp_srcs ${tcp}/*.c)
    add_library(freertos_plus_tcp STATIC
        ${tcp_srcs}
        ${tcp}/portable/BufferManagement/BufferAllocation_2.c
        ${tcp_driver}/NetworkInterface.c
        ${tcp_driver}/ether_lan9118/smsc9220_eth_drv.c)
    target_include_directories(freertos_plus_tcp
        SYSTEM PUBLIC ${tcp}/include ${tcp}/portable/Compiler/GCC
        PRIVATE ${tcp_driver}/ether_lan9118)
    target_link_libraries(freertos_plus_tcp PUBLIC freertos_kernel)
    set(net_libs ebisu_freertos_tcp freertos_plus_tcp)
endif()

if(EBISU_LTEST_TLS STREQUAL "polarssl")
    # PolarSSL with its configuration, under the name ebisu's CMake builds
    # its PolarSSL port for.
    set(tls_lib ${polarssl_SOURCE_DIR})
    file(GLOB polarssl_srcs ${tls_lib}/library/*.c)
    add_library(polarssl STATIC ${polarssl_srcs})
    target_include_directories(polarssl
        SYSTEM PUBLIC ${tls_lib}/include
        PRIVATE ${tls_lib}/library)
    target_compile_definitions(polarssl PUBLIC
        POLARSSL_CONFIG_FILE="${CMAKE_CURRENT_SOURCE_DIR}/lwip/polarssl_config.h")
    add_library(PolarSSL::polarssl ALIAS polarssl)
    set(tls_libs ebisu_polarssl polarssl)
else()
    # mbedTLS with its configuration, under the name ebisu's CMake builds its
    # mbedTLS port for.
    set(tls_lib ${mbedtls_SOURCE_DIR})
    file(GLOB mbedtls_srcs ${tls_lib}/library/*.c)
    add_library(mbedtls STATIC ${mbedtls_srcs})
    target_include_directories(mbedtls
        SYSTEM PUBLIC ${tls_lib}/include config
        PRIVATE ${tls_lib}/library)
    target_compile_definitions(mbedtls PUBLIC MBEDTLS_CONFIG_FILE="${mbedtls_config}")
    add_library(MbedTLS::mbedtls ALIAS mbedtls)
    set(tls_libs ebisu_mbedtls mbedtls)
endif()

set(BUILD_SHARED_LIBS OFF)
# The ports of ebisu_platform_socket.h, the large tests' socket: the TLS
# library's over lwIP's sockets or FreeRTOS-Plus-TCP's.
if(EBISU_LTEST_LWIP)
    set(EBISU_PLATFORM_TCP lwip CACHE STRING "" FORCE)
else()
    set(EBISU_PLATFORM_TCP freertos_tcp CACHE STRING "" FORCE)
endif()
set(EBISU_PLATFORM_TLS ${EBISU_LTEST_TLS} CACHE STRING "" FORCE)
add_subdirectory(${ebisu_root} ebisu EXCLUDE_FROM_ALL)

# The CA certificates into ca_pem.c, as the samples have them: the FreeRTOS
# sample's, or, with lwIP, the AmebaZ samples', which their mbedTLS takes.
if(EBISU_LTEST_LWIP)
    set(ca_file ${ebisu_root}/tio/amebaz-sample/ca.pem)
else()
    set(ca_file ${sample}/ca.pem)
endif()
set(EBISU_LTEST_CA_FILE ${ca_file} CACHE FILEPATH "The CA certificates, PEM")
file(STRINGS ${EBISU_LTEST_CA_FILE} ca_lines)
set(CA_PEM_LINES "")
foreach(line IN LISTS ca_lines)
    string(REPLACE "\\" "\\\\" line "${line}")
    string(REPLACE "\"" "\\\"" line "${line}")
    string(APPEND CA_PEM_LINES "    \"${line}\\n\"\n")
endforeach()
configure_file(${sample}/config/ca_pem.c.in ca_pem.c @ONLY)

# What runs a suite, as the small tests' firmware has it, with large_main.cpp,
# which sets the suite up: the network and the random generator, the
# sample's, with its mbedTLS mutexes, or lwip/'s, and TLS. The suite's task
# below FreeRTOS-Plus-TCP's, as the sample's tasks are; the tasks the tests
# start take its priority.
ebisu_test_catch()
ebisu_test_suite_runner(large_main.cpp ${sample}/log.c ${CMAKE_CURRENT_BINARY_DIR}/ca_pem.c)
target_compile_definitions(suite_runner PRIVATE SUITE_PRIORITY_ABOVE_IDLE=2)
if(EBISU_LTEST_LWIP)
    if(EBISU_LTEST_TLS STREQUAL "polarssl")
        target_sources(suite_runner PRIVATE lwip/net.c lwip/random_polarssl.c)
        set(board_defines EBISU_LTEST_BOARD EBISU_LTEST_LWIP EBISU_LTEST_POLARSSL)
    else()
        target_sources(suite_runner PRIVATE lwip/net.c lwip/random.c)
        set(board_defines EBISU_LTEST_BOARD EBISU_LTEST_LWIP)
    endif()
    # lwip/'s net.h and random.h before the sample's; lwIP's headers; and the
    # TLS library's ctr_drbg.c, which random.c or random_polarssl.c builds.
    target_include_directories(suite_runner BEFORE PRIVATE lwip)
    target_include_directories(suite_runner SYSTEM PRIVATE ${LWIP_INCLUDE_DIRS} ${tls_lib}/library)
    target_compile_definitions(suite_runner PRIVATE ${LWIP_DEFINITIONS})
else()
    target_sources(suite_runner PRIVATE
        ${sample}/mbedtls_threading.c ${sample}/net.c ${sample}/random.c)
    set(board_defines EBISU_LTEST_BOARD)
endif()
# The large tests' platform on the board, ltest_board.h, for
# tests/large_test/CMakeLists.txt to build each suite with.
set(board_libs ${tls_libs} ${net_libs} freertos_kernel)
add_library(ebisu_ltest_board INTERFACE)
target_include_directories(ebisu_ltest_board INTERFACE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(ebisu_ltest_board INTERFACE ${board_defines})
target_link_libraries(ebisu_ltest_board INTERFACE ${board_libs})

# ltest_platform.h's names too, as ltest_board.h has them, and the platform's
# socket, which large_main.cpp sets the TLS configuration up for.
target_include_directories(suite_runner PRIVATE
    ${sample} ${board} ${CMAKE_CURRENT_SOURCE_DIR} ${ebisu_root}/tests/large_test)
target_compile_definitions(suite_runner PRIVATE ${board_defines})
target_link_libraries(suite_runner PUBLIC ${board_libs} ebisu_platform_socket)
if(EBISU_LTEST_ENV_FILE)
    set_property(SOURCE large_main.cpp APPEND PROPERTY COMPILE_DEFINITIONS
        EBISU_LTEST_ENV_FILE="${EBISU_LTEST_ENV_FILE}")
endif()
set(EBISU_JKII_OBJS ebisu_jkii_objs ebisu_core_objs)
set(EBISU_KHC_OBJS ebisu_khc_objs ebisu_core_objs)
set(EBISU_KMQTT_OBJS ebisu_kmqtt_objs ebisu_core_objs)
set(EBISU_KII_OBJS ebisu_kii_objs ${EBISU_KHC_OBJS} ${EBISU_KMQTT_OBJS} ${EBISU_JKII_OBJS})
list(REMOVE_DUPLICATES EBISU_KII_OBJS)
set(EBISU_TIO_OBJS ebisu_tio_objs ${EBISU_KII_OBJS})
# Threads, which the suites link on a host only.
add_library(Threads::Threads INTERFACE IMPORTED)

# tests/large_test's, for a firmware of each suite: its sources, run in QEMU in
# the suite's working directory, with QEMU's user-mode networking on the
# board's Ethernet controller.
function(ebisu_add_test_suite name)
    cmake_parse_arguments(T "" "LABEL;WORKING_DIR" "SOURCES;LINK;INCLUDES;DEFINES" ${ARGN})
    add_executable(${name} ${T_SOURCES})
    target_compile_features(${name} PRIVATE cxx_std_14)
    target_compile_options(${name} PRIVATE -Wall)
    if(T_DEFINES)
        target_compile_definitions(${name} PRIVATE ${T_DEFINES})
    endif()
    target_link_libraries(${name} PRIVATE suite_runner ebisu_catch ${T_LINK})
    if(T_INCLUDES)
        target_include_directories(${name} PRIVATE ${T_INCLUDES})
    endif()
    ebisu_test_firmware(${name} SEMIHOSTED)
    ebisu_test_qemu(NAME ${name} TARGET ${name} WORKING_DIRECTORY ${T_WORKING_DIR}
        ARGS ${name} --colour-mode none
        QEMU_OPTIONS -netdev user,id=net0 -net nic,model=lan9118,netdev=net0)
    set_tests_properties(${name} PROPERTIES LABELS "${T_LABEL}" TIMEOUT 2400)
endfunction()

enable_testing()
# tests/large_test's paths start at ebisu's root, its project's directory.
set(PROJECT_SOURCE_DIR ${ebisu_root})
add_subdirectory(${ebisu_root}/tests/large_test large_test)
