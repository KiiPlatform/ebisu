# The tests of the socket and the name servers over FreeRTOS-Plus-TCP: a
# firmware for the MPS2 AN385 board QEMU emulates, which CTest runs in QEMU with
# run_tcp_test.py, against its servers on the host. FreeRTOS and
# FreeRTOS-Plus-TCP are built with their own CMake, and ebisu with its own, as
# an application builds them. See README.md.
cmake_minimum_required(VERSION 3.24)

# The board, its toolchain, and the kernel's and FreeRTOS-Plus-TCP's releases,
# as the tests' other firmwares have them.
include(${CMAKE_CURRENT_LIST_DIR}/../freertos_common/firmware.cmake)

project(ebisu_freertos_tcp_test C)

set(EBISU_TEST_KERNEL V11.3.3 CACHE STRING
    "The FreeRTOS kernel: V11.1.0, FreeRTOS LTS 202406's, or V11.3.3, the latest")
set(EBISU_TEST_PLUS_TCP V4.4.2 CACHE STRING
    "FreeRTOS-Plus-TCP: V4.2.6, FreeRTOS LTS 202406's, or V4.4.2, the latest")
option(EBISU_TEST_IPV6
    "FreeRTOS-Plus-TCP with IPv6, ipconfigUSE_IPv6, the tests' end-points IPv4 still" OFF)

# What FreeRTOS-Kernel's and FreeRTOS-Plus-TCP's CMake ask of an application:
# FreeRTOSConfig.h's and FreeRTOSIPConfig.h's directory, the port, the heap,
# and the network interface, the board's LAN9118.
add_library(freertos_config INTERFACE)
target_include_directories(freertos_config SYSTEM INTERFACE config ${board})
if(EBISU_TEST_IPV6)
    target_compile_definitions(freertos_config INTERFACE ipconfigUSE_IPv6=1)
endif()
set(FREERTOS_HEAP 3)
ebisu_test_freertos_kernel(${EBISU_TEST_KERNEL})
set(FREERTOS_PLUS_TCP_NETWORK_IF MPS2_AN385 CACHE STRING "" FORCE)
ebisu_test_freertos_plus_tcp(${EBISU_TEST_PLUS_TCP})
FetchContent_MakeAvailable(freertos_plus_tcp)

# ebisu, with its port to FreeRTOS-Plus-TCP, which its CMake builds as the
# kernel's and FreeRTOS-Plus-TCP's targets are there.
set(BUILD_SHARED_LIBS OFF)
add_subdirectory(${ebisu_root} ebisu EXCLUDE_FROM_ALL)

add_executable(freertos_tcp_test
    freertos_tcp_test.c
    ${ebisu_test_common}/firmware.c
    ${ebisu_test_common}/plus_tcp_hooks.c
    ${board}/board.c
    ${board}/startup.c
    ${board}/syscalls.c)
set_target_properties(freertos_tcp_test PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
    C_EXTENSIONS ON)
target_include_directories(freertos_tcp_test PRIVATE ${board} ${ebisu_test_common})
target_compile_options(freertos_tcp_test PRIVATE -Wall -Werror)
target_link_libraries(freertos_tcp_test PRIVATE
    ebisu_freertos_tcp ebisu_dns_probe freertos_plus_tcp_network_if freertos_kernel)
ebisu_test_firmware(freertos_tcp_test)

enable_testing()
find_program(QEMU_SYSTEM_ARM qemu-system-arm REQUIRED)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_test(NAME freertos_tcp
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/run_tcp_test.py
        ${QEMU_SYSTEM_ARM} $<TARGET_FILE:freertos_tcp_test>)
set_tests_properties(freertos_tcp PROPERTIES TIMEOUT 360)
