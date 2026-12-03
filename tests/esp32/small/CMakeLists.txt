# A suite of tests/small_test, EBISU_TEST_CONFIG, as a firmware for the ESP32
# Espressif's QEMU emulates, on ebisu's ESP-IDF component, with its files, its
# directory's data, on a FAT partition. See tests/esp32/README.md.
cmake_minimum_required(VERSION 3.16)
include(${CMAKE_CURRENT_LIST_DIR}/../common/ebisu_component.cmake)
set(EBISU_TEST_CONFIG core CACHE STRING
    "The suite of tests/small_test: core, jkii, khc, kmqtt, kii, tio or system")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(ebisu_small_test)
# The suite's files, its directory's data, as tests/small_test has them, for
# the partition's image.
set(fs ${CMAKE_BINARY_DIR}/fs)
file(REMOVE_RECURSE ${fs})
file(MAKE_DIRECTORY ${fs})
if(IS_DIRECTORY ${ebisu_root}/tests/small_test/${EBISU_TEST_CONFIG}/data)
    file(COPY ${ebisu_root}/tests/small_test/${EBISU_TEST_CONFIG}/data DESTINATION ${fs})
endif()
fatfs_create_spiflash_image(storage ${fs} FLASH_IN_PROJECT)
