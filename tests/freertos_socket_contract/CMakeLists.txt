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

# The board, its toolchain, the kernel's and FreeRTOS-Plus-TCP's releases, and
# what runs a suite, as the tests' other firmwares have them.
include(${CMAKE_CURRENT_LIST_DIR}/../freertos_common/firmware.cmake)

project(ebisu_freertos_socket_contract C CXX)

# The versions tests/freertos_tcp tests the socket with, as it has them.
set(EBISU_TEST_KERNEL V11.3.3 CACHE STRING
    "The FreeRTOS kernel: V11.1.0, FreeRTOS LTS 202406's, or V11.3.3, the latest")
set(EBISU_TEST_PLUS_TCP V4.4.2 CACHE STRING
    "FreeRTOS-Plus-TCP: V4.2.6, FreeRTOS LTS 202406's, or V4.4.2, the latest")
option(EBISU_TEST_IPV6
    "FreeRTOS-Plus-TCP with IPv6, ipconfigUSE_IPv6, the suites' end-points IPv4 still" OFF)

# FreeRTOS's configuration, tests/freertos_tcp's, and FreeRTOS-Plus-TCP's,
# config/'s, which is tests/freertos_tcp's with changes for the suites.
add_library(freertos_config INTERFACE)
target_include_directories(freertos_config SYSTEM INTERFACE
    config ${ebisu_root}/tests/freertos_tcp/config ${board})
if(EBISU_TEST_IPV6)
    target_compile_definitions(freertos_config INTERFACE ipconfigUSE_IPv6=1)
endif()
set(FREERTOS_HEAP 3)
ebisu_test_freertos_kernel(${EBISU_TEST_KERNEL})
# The network interface is the suites' own, test_network.c, as an
# application's: FreeRTOS-Plus-TCP's target for it, which its CMake leaves to
# the application.
set(FREERTOS_PLUS_TCP_NETWORK_IF A_CUSTOM_NETWORK_IF CACHE STRING "" FORCE)
ebisu_test_freertos_plus_tcp(${EBISU_TEST_PLUS_TCP})
FetchContent_MakeAvailable(freertos_plus_tcp)
add_library(freertos_plus_tcp_network_if STATIC test_network.c)
target_include_directories(freertos_plus_tcp_network_if PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(freertos_plus_tcp_network_if PRIVATE -Wall -Werror)
target_link_libraries(freertos_plus_tcp_network_if PRIVATE freertos_kernel freertos_plus_tcp)

set(BUILD_SHARED_LIBS OFF)
add_subdirectory(${ebisu_root} ebisu EXCLUDE_FROM_ALL)

# Catch2, and what runs a suite, as tests/freertos_small has them, once the
# network is up, with FreeRTOS-Plus-TCP's hooks of the application's.
ebisu_test_catch()
ebisu_test_suite_runner(suite_network.c ${ebisu_test_common}/plus_tcp_hooks.c)
target_link_libraries(suite_runner PUBLIC freertos_plus_tcp freertos_plus_tcp_network_if)

enable_testing()

function(add_contract name source)
    add_executable(${name} ${source})
    target_compile_features(${name} PRIVATE cxx_std_14)
    target_compile_options(${name} PRIVATE -Wall)
    target_compile_definitions(${name} PRIVATE
        EBISU_TEST_SOCKET_FREERTOS_TCP EBISU_TEST_FREERTOS)
    target_link_libraries(${name} PRIVATE suite_runner ebisu_freertos_tcp ebisu_core_objs)
    ebisu_test_firmware(${name} SEMIHOSTED)
    # With Catch's console reporter, as tests/freertos_small has it: its JUnit
    # one keeps every assertion's result until the end. No colours: Catch can't
    # tell semihosting's output isn't a terminal.
    ebisu_test_qemu(NAME ${name} TARGET ${name} ARGS ${name} --colour-mode none)
    set_tests_properties(${name} PROPERTIES TIMEOUT 600)
endfunction()

add_contract(freertos_socket_contract
    ${ebisu_root}/tests/small_test/socket_contract/socket_contract_test.cpp)
add_contract(freertos_dns_contract
    ${ebisu_root}/tests/small_test/dns_contract/dns_contract_test.cpp)
