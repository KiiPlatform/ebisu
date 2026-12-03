# A suite of tests/large_test, EBISU_TEST_CONFIG, as a firmware for the ESP32
# Espressif's QEMU emulates, on ebisu's ESP-IDF component, against the live
# application. See tests/esp32/README.md.
cmake_minimum_required(VERSION 3.16)
include(${CMAKE_CURRENT_LIST_DIR}/../common/ebisu_component.cmake)
set(EBISU_TEST_CONFIG khc CACHE STRING "The suite of tests/large_test: khc, kii or tio")
# The network, as the ESP32 sample brings it up.
set(EXTRA_COMPONENT_DIRS $ENV{IDF_PATH}/examples/common_components/protocol_examples_common)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(ebisu_large_test)
