# The FreeRTOS port's tests, tests/freertos/freertos_port_test.c, as a firmware
# for the ESP32 Espressif's QEMU emulates, on ESP-IDF's FreeRTOS: two cores, and
# ticks of 32 bits at CONFIG_FREERTOS_HZ. See tests/esp32/README.md.
cmake_minimum_required(VERSION 3.16)
include(${CMAKE_CURRENT_LIST_DIR}/../common/ebisu_component.cmake)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# The tick count starts 5 seconds before it overflows, as tests/freertos's
# configurations start it 3 seconds before: ESP-IDF takes a second or two in
# QEMU to reach app_main.
idf_build_set_property(COMPILE_DEFINITIONS
    "configINITIAL_TICK_COUNT=(0xffffffffu - 5u * CONFIG_FREERTOS_HZ)" APPEND)
project(ebisu_freertos_port_test)
