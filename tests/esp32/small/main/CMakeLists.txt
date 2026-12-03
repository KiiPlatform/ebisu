# The suite, EBISU_TEST_CONFIG, with the sources and include directories
# tests/small_test/suites.cmake gives it, Catch, common/catch_runner.cpp, which
# runs it, and small_files.cpp. ebisu is required as idf_component.yml has
# it.
get_filename_component(ebisu ${CMAKE_CURRENT_LIST_DIR}/../../../.. ABSOLUTE)
set(tests ${ebisu}/tests)
include(${tests}/small_test/suites.cmake)
set(suite ${EBISU_TEST_CONFIG})
set(srcs
    small_files.cpp
    ${tests}/catch_amalgamated.cpp
    ${tests}/catch_main.cpp
    ${tests}/esp32/common/board_esp32.c
    ${tests}/esp32/common/catch_runner.cpp
    ${tests}/esp32/common/test_input.c)
set(includes . ${tests} ${tests}/esp32/common ${ebisu}/tio/freertos-sample/board)
set(defines CATCH_CONFIG_NO_POSIX_SIGNALS)
if(suite STREQUAL "system")
    list(APPEND srcs ${small_test_system_sources})
    list(APPEND defines EBISU_TEST_SYSTEM_FREERTOS)
elseif(suite STREQUAL "kii" OR suite STREQUAL "tio")
    # With sessions, as the component builds them by default.
    list(APPEND srcs ${small_test_${suite}_sources} ${small_test_${suite}_session_sources})
    list(APPEND includes ${small_test_${suite}_includes})
elseif(suite MATCHES "^(core|jkii|khc|kmqtt)$")
    list(APPEND srcs ${small_test_${suite}_sources})
    list(APPEND includes ${small_test_${suite}_includes})
elseif(NOT CMAKE_BUILD_EARLY_EXPANSION)
    message(FATAL_ERROR "No suite ${suite}: EBISU_TEST_CONFIG is one of core, jkii, khc, "
        "kmqtt, kii, tio and system")
endif()
idf_component_register(
    SRCS ${srcs}
    INCLUDE_DIRS ${includes}
    REQUIRES esp_driver_uart fatfs vfs wear_levelling
    # The test cases register themselves: nothing else refers to their files.
    WHOLE_ARCHIVE)
if(CMAKE_BUILD_EARLY_EXPANSION)
    return()
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE ${defines})
set_source_files_properties(${tests}/catch_amalgamated.cpp PROPERTIES
    COMPILE_DEFINITIONS CATCH_AMALGAMATED_CUSTOM_MAIN)
set_source_files_properties(${tests}/catch_main.cpp PROPERTIES
    COMPILE_DEFINITIONS main=ebisu_test_main)
# The suites open their files by paths relative to their directory, which
# ESP-IDF has no notion of: small_files.cpp's __wrap_fopen() takes them to the
# partition.
target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=fopen")
