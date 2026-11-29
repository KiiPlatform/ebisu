# What every socket does, and what every system's name servers do, the suites
# of tests/small_test/socket_contract and tests/small_test/dns_contract, on
# FreeRTOS-Plus-TCP: each built as a firmware for the MPS2 AN385 board QEMU
# emulates, a Cortex-M3, that runs it in a FreeRTOS task, and its peers and
# name servers on FreeRTOS-Plus-TCP's sockets too, on a loopback interface of
# the suites' own, test_network.c.
# CTest runs each in QEMU. FreeRTOS-Kernel and FreeRTOS-Plus-TCP are built with
# their own CMake and ebisu with its own, as an application builds them. See
# README.md.
cmake_minimum_required(VERSION 3.24)

get_filename_component(ebisu_root ${CMAKE_CURRENT_LIST_DIR}/../.. ABSOLUTE)
set(board ${ebisu_root}/tio/freertos-sample/board)
if(NOT CMAKE_TOOLCHAIN_FILE)
    set(CMAKE_TOOLCHAIN_FILE ${ebisu_root}/tio/freertos-sample/arm-none-eabi.cmake)
endif()

project(ebisu_freertos_socket_contract C CXX)

# The versions tests/freertos_tcp tests the socket with, as it has them.
set(EBISU_TEST_KERNEL V11.3.3 CACHE STRING
    "The FreeRTOS kernel: V11.1.0, FreeRTOS LTS 202406's, or V11.3.3, the latest")
set(EBISU_TEST_PLUS_TCP V4.4.2 CACHE STRING
    "FreeRTOS-Plus-TCP: V4.2.6, FreeRTOS LTS 202406's, or V4.4.2, the latest")
option(EBISU_TEST_IPV6
    "FreeRTOS-Plus-TCP with IPv6, ipconfigUSE_IPv6, the suites' end-points IPv4 still" OFF)

set(kernel_sha256_V11.1.0 eebd58aa71a623c9381f25f77b708c0ed14ef995a8913e2460fe9f286bb271eb)
set(kernel_sha256_V11.3.3 dd728be9ecfdcea4121b89ed015dff77eb0d3fa8ce2bff4b660da748b298990f)
set(plus_tcp_sha256_V4.2.6 76190ec494c584104bec69fcfa7b17868cb3691fff2e133bf18eed557e7a6145)
set(plus_tcp_sha256_V4.4.2 bea95f97c6eecfc957e3fba411a21055ef9f26906b3268bee911a7d2756bf181)
if(NOT DEFINED kernel_sha256_${EBISU_TEST_KERNEL})
    message(FATAL_ERROR "No such kernel to test with: ${EBISU_TEST_KERNEL}")
endif()
if(NOT DEFINED plus_tcp_sha256_${EBISU_TEST_PLUS_TCP})
    message(FATAL_ERROR "No such FreeRTOS-Plus-TCP to test with: ${EBISU_TEST_PLUS_TCP}")
endif()

include(FetchContent)
FetchContent_Declare(freertos_kernel
    URL https://github.com/FreeRTOS/FreeRTOS-Kernel/releases/download/${EBISU_TEST_KERNEL}/FreeRTOS-Kernel${EBISU_TEST_KERNEL}.zip
    URL_HASH SHA256=${kernel_sha256_${EBISU_TEST_KERNEL}}
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_Declare(freertos_plus_tcp
    URL https://github.com/FreeRTOS/FreeRTOS-Plus-TCP/releases/download/${EBISU_TEST_PLUS_TCP}/FreeRTOS-Plus-TCP-${EBISU_TEST_PLUS_TCP}.zip
    URL_HASH SHA256=${plus_tcp_sha256_${EBISU_TEST_PLUS_TCP}}
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)

add_library(freertos_config INTERFACE)
target_include_directories(freertos_config SYSTEM INTERFACE config ${board})
if(EBISU_TEST_IPV6)
    target_compile_definitions(freertos_config INTERFACE ipconfigUSE_IPv6=1)
endif()
set(FREERTOS_PORT GCC_ARM_CM3)
set(FREERTOS_HEAP 3)
# The network interface is the suites' own, test_network.c, as an
# application's: FreeRTOS-Plus-TCP's target for it, which its CMake leaves to
# the application.
set(FREERTOS_PLUS_TCP_NETWORK_IF A_CUSTOM_NETWORK_IF CACHE STRING "" FORCE)
FetchContent_MakeAvailable(freertos_kernel freertos_plus_tcp)
add_library(freertos_plus_tcp_network_if STATIC test_network.c)
target_include_directories(freertos_plus_tcp_network_if PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(freertos_plus_tcp_network_if PRIVATE -Wall -Werror)
target_link_libraries(freertos_plus_tcp_network_if PRIVATE freertos_kernel freertos_plus_tcp)

set(BUILD_SHARED_LIBS OFF)
add_subdirectory(${ebisu_root} ebisu EXCLUDE_FROM_ALL)

# Catch2, as tests/freertos_small builds it: its main() renamed, for the suite's
# task to call.
add_library(ebisu_catch STATIC
    ${ebisu_root}/tests/catch_amalgamated.cpp
    ${ebisu_root}/tests/catch_main.cpp)
target_include_directories(ebisu_catch PUBLIC ${ebisu_root}/tests)
target_compile_features(ebisu_catch PUBLIC cxx_std_14)
target_compile_definitions(ebisu_catch
    PUBLIC CATCH_CONFIG_NO_POSIX_SIGNALS
    PRIVATE CATCH_AMALGAMATED_CUSTOM_MAIN)
set_property(SOURCE ${ebisu_root}/tests/catch_main.cpp APPEND PROPERTY
    COMPILE_DEFINITIONS main=ebisu_test_main)

add_library(suite_runner OBJECT
    suite_main.cpp
    syscalls.c
    ${board}/board.c
    ${board}/startup.c)
target_include_directories(suite_runner PRIVATE ${board})
target_compile_options(suite_runner PRIVATE -Wall -Werror)
target_link_libraries(suite_runner PUBLIC freertos_kernel freertos_plus_tcp
    freertos_plus_tcp_network_if ebisu_catch)

find_program(QEMU_SYSTEM_ARM qemu-system-arm REQUIRED)
enable_testing()

function(add_contract name source)
    add_executable(${name} ${source})
    set_target_properties(${name} PROPERTIES
        SUFFIX .elf
        LINK_DEPENDS ${board}/mps2_an385.ld)
    target_compile_features(${name} PRIVATE cxx_std_14)
    target_compile_options(${name} PRIVATE -Wall)
    target_compile_definitions(${name} PRIVATE
        EBISU_TEST_SOCKET_FREERTOS_TCP EBISU_TEST_FREERTOS)
    target_link_libraries(${name} PRIVATE suite_runner ebisu_freertos_tcp ebisu_core_objs)
    target_link_options(${name} PRIVATE
        -nostartfiles
        --specs=rdimon.specs
        -T ${board}/mps2_an385.ld
        -Wl,--gc-sections)
    # With Catch's console reporter, as tests/freertos_small has it: its JUnit
    # one keeps every assertion's result until the end. No colours: Catch can't
    # tell semihosting's output isn't a terminal.
    add_test(NAME ${name}
        COMMAND ${QEMU_SYSTEM_ARM} -machine mps2-an385 -cpu cortex-m3
            -display none -monitor none -serial stdio
            -semihosting-config enable=on,target=native,arg=${name},arg=--colour-mode,arg=none
            -kernel $<TARGET_FILE:${name}>)
    set_tests_properties(${name} PROPERTIES TIMEOUT 600)
endfunction()

add_contract(freertos_socket_contract
    ${ebisu_root}/tests/small_test/socket_contract/socket_contract_test.cpp)
add_contract(freertos_dns_contract
    ${ebisu_root}/tests/small_test/dns_contract/dns_contract_test.cpp)
