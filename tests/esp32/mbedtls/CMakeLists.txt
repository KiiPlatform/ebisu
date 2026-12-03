# The mbedTLS port's suite, tests/small_test/tls_over_socket's, as a firmware
# for the ESP32 Espressif's QEMU emulates, on ebisu's ESP-IDF component,
# against the suite's TLS servers, which tls_test_helper, built in helper/,
# makes on the host. See tests/esp32/README.md.
cmake_minimum_required(VERSION 3.16)
include(${CMAKE_CURRENT_LIST_DIR}/../common/ebisu_component.cmake)
# The network, as the ESP32 sample brings it up.
set(EXTRA_COMPONENT_DIRS $ENV{IDF_PATH}/examples/common_components/protocol_examples_common)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(ebisu_mbedtls_test)
# The partition for the suite's file of CA certificates, empty.
set(fs ${CMAKE_BINARY_DIR}/fs)
file(REMOVE_RECURSE ${fs})
file(MAKE_DIRECTORY ${fs})
fatfs_create_spiflash_image(storage ${fs} FLASH_IN_PROJECT)
