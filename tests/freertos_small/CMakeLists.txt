# ebisu's small tests, the suites tests/small_test defines, each built as a
# firmware for the MPS2 AN385 board QEMU emulates, a Cortex-M3, with newlib and
# its C++ library, which runs the suite in a FreeRTOS task. CTest runs each in
# QEMU. FreeRTOS is built with FreeRTOS-Kernel's own CMake and ebisu with its
# own, as an application builds them. See README.md.
cmake_minimum_required(VERSION 3.24)

# The board, its toolchain, the kernel's releases, and what runs a suite, as
# the tests' other firmwares have them.
include(${CMAKE_CURRENT_LIST_DIR}/../freertos_common/firmware.cmake)

project(ebisu_freertos_small_test C CXX)

# The kernel the sample is tested with, the latest: the suites ask nothing of
# FreeRTOS but a task to run in. heap_3: malloc(), which the suites' C++
# allocates from too.
add_library(freertos_config INTERFACE)
target_include_directories(freertos_config SYSTEM INTERFACE config)
set(FREERTOS_HEAP 3)
ebisu_test_freertos_kernel(V11.3.3)

set(BUILD_SHARED_LIBS OFF)
add_subdirectory(${ebisu_root} ebisu EXCLUDE_FROM_ALL)

# As tests/CMakeLists.txt has it, for tests/small_test's suites.
ebisu_test_catch()
set(EBISU_JKII_OBJS ebisu_jkii_objs ebisu_core_objs)
set(EBISU_KHC_OBJS ebisu_khc_objs ebisu_core_objs)
set(EBISU_KMQTT_OBJS ebisu_kmqtt_objs ebisu_core_objs)
# As tests/CMakeLists.txt has it: kii's and tio's suites run over khc and kmqtt,
# which this build has.
set(EBISU_TEST_CLIENTS TRUE)
set(EBISU_KII_OBJS ebisu_kii_objs ${EBISU_KHC_OBJS} ${EBISU_KMQTT_OBJS} ${EBISU_JKII_OBJS})
list(REMOVE_DUPLICATES EBISU_KII_OBJS)
set(EBISU_TIO_OBJS ebisu_tio_objs ${EBISU_KII_OBJS})
# Threads, which the suites link for the files left out below only.
add_library(Threads::Threads INTERFACE IMPORTED)

# The files of tests/small_test that don't run here, and why.
set(left_out
    # It logs from several std::threads at once.
    core/log_test.cpp
    # It runs tasks on std::thread.
    kii/session_test.cpp)

# What runs a suite: the board, the FreeRTOS task the suite runs in, and the
# C library's calls, over semihosting, for the suites' files and output.
ebisu_test_suite_runner()

# tests/small_test's, for a firmware of each suite: its sources but those left
# out, run in QEMU in the suite's working directory, which semihosting opens
# the suite's files in.
function(ebisu_add_test_suite name)
    cmake_parse_arguments(T "" "LABEL;WORKING_DIR" "SOURCES;LINK;INCLUDES;DEFINES" ${ARGN})
    set(sources "")
    foreach(source IN LISTS T_SOURCES)
        if(NOT source IN_LIST left_out)
            list(APPEND sources ${source})
        endif()
    endforeach()

    add_executable(${name} ${sources})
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

    # With Catch's console reporter: its JUnit one keeps every assertion's
    # result until the end, more than the board's memory holds for some
    # suites. The suite's name is its first argument, as a program's is. No
    # colours: Catch can't tell semihosting's output isn't a terminal.
    ebisu_test_qemu(NAME ${name} TARGET ${name} WORKING_DIRECTORY ${T_WORKING_DIR}
        ARGS ${name} --colour-mode none)
    set_tests_properties(${name} PROPERTIES LABELS "${T_LABEL}" TIMEOUT 600)
endfunction()

enable_testing()
# tests/small_test's paths start at ebisu's root, its project's directory.
set(PROJECT_SOURCE_DIR ${ebisu_root})
add_subdirectory(${ebisu_root}/tests/small_test small_test)

# The way a suite fails, which the suites passing never take: Catch fails a
# run that runs no test case, as one whose test case it can't find, for the
# firmware to end QEMU with 1.
ebisu_test_qemu(NAME small_test_tio_fails TARGET small_test_tio
    WORKING_DIRECTORY ${ebisu_root}/tests/small_test/tio
    ARGS small_test_tio --colour-mode none no-such-test)
set_tests_properties(small_test_tio_fails PROPERTIES LABELS small TIMEOUT 60 WILL_FAIL TRUE)
