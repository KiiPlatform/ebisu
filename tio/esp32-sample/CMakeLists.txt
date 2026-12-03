# The ESP32 sample, an ESP-IDF project. ebisu is ebisu's ESP-IDF component, of
# this checkout, which main/idf_component.yml takes; the network, Wi-Fi on a
# board or Ethernet under QEMU, is brought up by ESP-IDF's
# protocol_examples_common.
cmake_minimum_required(VERSION 3.16)

# ESP-IDF names a component of a directory of the project's by the directory,
# and main/idf_component.yml takes ebisu's checkout, two directories up, as the
# component ebisu: a checkout of another name would be a component of that name.
get_filename_component(ebisu_root ${CMAKE_CURRENT_LIST_DIR}/../.. ABSOLUTE)
get_filename_component(ebisu_root_name ${ebisu_root} NAME)
if(NOT ebisu_root_name STREQUAL "ebisu")
    message(FATAL_ERROR "ebisu's checkout, ${ebisu_root}, has to be a directory named ebisu, "
        "the component's name, for ESP-IDF to take it as the component ebisu")
endif()

set(EXTRA_COMPONENT_DIRS $ENV{IDF_PATH}/examples/common_components/protocol_examples_common)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(ebisu_esp32_sample)
