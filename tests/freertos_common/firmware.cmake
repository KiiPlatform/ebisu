# What the tests' firmwares share, for the MPS2 AN385 board QEMU emulates, a
# Cortex-M3: the FreeRTOS sample's board, in board, and its toolchain, unless
# told otherwise; the kernel's and FreeRTOS-Plus-TCP's releases, from
# kernel.cmake and plus_tcp.cmake; and the functions below. Included before
# project(), for the toolchain. See README.md.

get_filename_component(ebisu_root ${CMAKE_CURRENT_LIST_DIR}/../.. ABSOLUTE)
set(ebisu_test_common ${CMAKE_CURRENT_LIST_DIR})
set(board ${ebisu_root}/tio/freertos-sample/board)
if(NOT CMAKE_TOOLCHAIN_FILE)
    set(CMAKE_TOOLCHAIN_FILE ${ebisu_root}/tio/freertos-sample/arm-none-eabi.cmake)
endif()
include(${CMAKE_CURRENT_LIST_DIR}/kernel.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/plus_tcp.cmake)

# Catch2, as tests/CMakeLists.txt builds it, as ebisu_catch: its main() named
# ebisu_test_main(), which suite_main.cpp calls, and no signals to catch.
function(ebisu_test_catch)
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
endfunction()

# What runs a suite of Catch's, as suite_runner: the board, suite_main.cpp's
# task, firmware.c's hooks, and the C library's calls, over semihosting, with
# the sources given, which set the suite up, as firmware.h has it. After
# ebisu_test_catch().
function(ebisu_test_suite_runner)
    add_library(suite_runner OBJECT
        ${ebisu_test_common}/suite_main.cpp
        ${ebisu_test_common}/firmware.c
        ${ebisu_test_common}/syscalls.c
        ${board}/board.c
        ${board}/startup.c
        ${ARGN})
    target_include_directories(suite_runner PRIVATE ${board} ${ebisu_test_common})
    target_compile_options(suite_runner PRIVATE -Wall -Werror)
    target_link_libraries(suite_runner PUBLIC freertos_kernel ebisu_catch)
endfunction()

# A firmware of target: an ELF, linked for the board, started by the board's
# start-up code, not the C library's, with what nothing uses left out. With
# SEMIHOSTED, the C library's calls go over semihosting, librdimon's.
function(ebisu_test_firmware target)
    cmake_parse_arguments(F "SEMIHOSTED" "" "" ${ARGN})
    set_target_properties(${target} PROPERTIES
        SUFFIX .elf
        LINK_DEPENDS ${board}/mps2_an385.ld)
    if(F_SEMIHOSTED)
        target_link_options(${target} PRIVATE --specs=rdimon.specs)
    endif()
    target_link_options(${target} PRIVATE
        -nostartfiles
        -T ${board}/mps2_an385.ld
        -Wl,--gc-sections)
endfunction()

# A test of CTest's that runs a firmware in QEMU on the board, with its
# console on the test's output, and its command line, ARGS, joined with spaces,
# over semihosting:
#   ebisu_test_qemu(NAME <name> TARGET <target> [WORKING_DIRECTORY <dir>]
#                   [ARGS <arg>...] [QEMU_OPTIONS <option>...])
function(ebisu_test_qemu)
    cmake_parse_arguments(Q "" "NAME;TARGET;WORKING_DIRECTORY" "ARGS;QEMU_OPTIONS" ${ARGN})
    find_program(QEMU_SYSTEM_ARM qemu-system-arm REQUIRED)
    set(semihosting enable=on,target=native)
    foreach(arg IN LISTS Q_ARGS)
        string(APPEND semihosting ",arg=${arg}")
    endforeach()
    if(Q_WORKING_DIRECTORY)
        set(directory WORKING_DIRECTORY ${Q_WORKING_DIRECTORY})
    endif()
    add_test(NAME ${Q_NAME}
        COMMAND ${QEMU_SYSTEM_ARM} -machine mps2-an385 -cpu cortex-m3
            -display none -monitor none -serial stdio
            -semihosting-config ${semihosting}
            ${Q_QEMU_OPTIONS}
            -kernel $<TARGET_FILE:${Q_TARGET}>
        ${directory})
endfunction()
