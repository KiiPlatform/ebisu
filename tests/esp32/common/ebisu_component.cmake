# Included by each test project here before ESP-IDF's project.cmake: the
# project's main/idf_component.yml takes ebisu's checkout as the component
# ebisu, which ESP-IDF names by its directory, as the ESP32 sample does: see
# tio/esp32-sample/CMakeLists.txt.
get_filename_component(ebisu_root ${CMAKE_CURRENT_LIST_DIR}/../../.. ABSOLUTE)
get_filename_component(ebisu_root_name ${ebisu_root} NAME)
if(NOT ebisu_root_name STREQUAL "ebisu")
    message(FATAL_ERROR "ebisu's checkout, ${ebisu_root}, has to be a directory named ebisu, "
        "the component's name, for ESP-IDF to take it as the component ebisu")
endif()
