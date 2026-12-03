# A suite of tests/large_test, EBISU_TEST_CONFIG, with the sources
# and include directories tests/large_test/CMakeLists.txt gives it, Catch, and
# what large_main.cpp and ltest_board.h take of the ESP32 sample's and of
# tests/esp32/common. ebisu is required as idf_component.yml has it.
get_filename_component(ebisu ${CMAKE_CURRENT_LIST_DIR}/../../../.. ABSOLUTE)
set(tests ${ebisu}/tests)
set(large ${tests}/large_test)
set(srcs
    large_main.cpp
    ${tests}/catch_amalgamated.cpp
    ${tests}/catch_main.cpp
    ${tests}/esp32/common/board_esp32.c
    ${tests}/esp32/common/test_input.c
    ${ebisu}/tio/esp32-sample/main/sample_log.c
    ${large}/secure_socket.cpp)
set(includes
    .
    ${tests}
    ${tests}/esp32/common
    ${ebisu}/tio/freertos-sample/board
    ${ebisu}/tio/esp32-sample/main
    ${large})
set(suite ${EBISU_TEST_CONFIG})
if(suite STREQUAL "kii")
    list(APPEND srcs
        ${large}/kii/api_call_test.cpp
        ${large}/kii/mqtt_test.cpp
        ${large}/kii/object_test.cpp
        ${large}/kii/push_test.cpp
        ${large}/kii/server_code_test.cpp
        ${large}/kii/session_test.cpp
        ${large}/kii/thing_test.cpp
        ${large}/kii/ti_test.cpp)
    list(APPEND includes ${large}/kii)
elseif(suite STREQUAL "tio")
    list(APPEND srcs ${large}/tio/tio_test.cpp)
    list(APPEND includes ${large}/kii)
elseif(suite STREQUAL "khc")
    list(APPEND srcs ${large}/khc/get_test.cpp ${large}/khc/post_error_test.cpp
        ${large}/khc/post_test.cpp)
    list(APPEND includes ${large}/khc ${ebisu}/khc/src)
elseif(NOT CMAKE_BUILD_EARLY_EXPANSION)
    message(FATAL_ERROR "No suite ${suite}: EBISU_TEST_CONFIG is one of khc, kii and tio")
endif()
idf_component_register(
    SRCS ${srcs}
    INCLUDE_DIRS ${includes}
    REQUIRES esp_driver_uart esp_event esp_netif esp_timer nvs_flash protocol_examples_common
    EMBED_TXTFILES ${ebisu}/tio/freertos-sample/ca.pem
    # The test cases register themselves: nothing else refers to their files.
    WHOLE_ARCHIVE)
if(CMAKE_BUILD_EARLY_EXPANSION)
    return()
endif()
# The application, as for tests/large_test: APP_ID and DEFAULT_SITE in the
# environment when the build is configured.
if("$ENV{APP_ID}" STREQUAL "" OR "$ENV{DEFAULT_SITE}" STREQUAL "")
    message(FATAL_ERROR "Set APP_ID and DEFAULT_SITE in the environment, as for tests/large_test")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    EBISU_LTEST_BOARD _APP_ID=$ENV{APP_ID} _DEFAULT_SITE=$ENV{DEFAULT_SITE}
    CATCH_CONFIG_NO_POSIX_SIGNALS)
# khc's suite, which needs no credentials.
if(suite STREQUAL "khc")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE EBISU_LTEST_SUITE_KHC)
endif()
set_source_files_properties(${tests}/catch_amalgamated.cpp PROPERTIES
    COMPILE_DEFINITIONS CATCH_AMALGAMATED_CUSTOM_MAIN)
set_source_files_properties(${tests}/catch_main.cpp PROPERTIES
    COMPILE_DEFINITIONS main=ebisu_test_main)
