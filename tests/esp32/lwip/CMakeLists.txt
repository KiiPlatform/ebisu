# A suite of tests/lwip, EBISU_TEST_CONFIG: lwip, the lwIP socket's and name
# servers' own, socket_contract or dns_contract, those every socket and every
# system's name servers meet, as a firmware for the ESP32 Espressif's QEMU
# emulates, on ESP-IDF's lwIP, with the suites' peers on its loopback. See
# tests/esp32/README.md.
cmake_minimum_required(VERSION 3.16)
include(${CMAKE_CURRENT_LIST_DIR}/../common/ebisu_component.cmake)
set(EBISU_TEST_CONFIG lwip CACHE STRING
    "The suite of tests/lwip: lwip, socket_contract or dns_contract")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# lwIP's local host list, for the name the suites look up, server.test, which
# ESP-IDF leaves out, and lwIP's opt.h has unless defined.
idf_build_set_property(COMPILE_DEFINITIONS "DNS_LOCAL_HOSTLIST=1" APPEND)
idf_build_set_property(COMPILE_DEFINITIONS "DNS_LOCAL_HOSTLIST_IS_DYNAMIC=1" APPEND)
project(ebisu_lwip_test)
