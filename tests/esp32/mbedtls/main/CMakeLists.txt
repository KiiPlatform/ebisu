# The suite, tls_over_socket_test.cpp, built for the mbedTLS port, with
# tls_test_remote.cpp, which asks tls_test_helper on the host for its servers,
# Catch, common/catch_runner.cpp, which runs it, and mbedtls_start.cpp. ebisu
# is required as idf_component.yml has it.
get_filename_component(ebisu ${CMAKE_CURRENT_LIST_DIR}/../../../.. ABSOLUTE)
set(tests ${ebisu}/tests)
set(suite ${tests}/small_test/tls_over_socket)
idf_component_register(
    SRCS
        mbedtls_start.cpp
        ${suite}/tls_over_socket_test.cpp
        ${suite}/tls_test_remote.cpp
        ${tests}/catch_amalgamated.cpp
        ${tests}/catch_main.cpp
        ${tests}/esp32/common/board_esp32.c
        ${tests}/esp32/common/catch_runner.cpp
        ${tests}/esp32/common/test_input.c
    INCLUDE_DIRS . ${suite} ${tests} ${tests}/esp32/common ${ebisu}/tio/freertos-sample/board
    REQUIRES esp_driver_uart esp_event esp_netif fatfs nvs_flash protocol_examples_common vfs
        wear_levelling
    # The test cases register themselves: nothing else refers to their file.
    WHOLE_ARCHIVE)
if(CMAKE_BUILD_EARLY_EXPANSION)
    return()
endif()
# The suite for the mbedTLS port, with its file where mbedtls_start.cpp
# mounts the partition, and Catch without POSIX's signals, which ESP-IDF
# hasn't.
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    EBISU_TEST_TLS_MBEDTLS EBISU_TEST_FILES_DIR="/fs" CATCH_CONFIG_NO_POSIX_SIGNALS)
set_source_files_properties(${tests}/catch_amalgamated.cpp PROPERTIES
    COMPILE_DEFINITIONS CATCH_AMALGAMATED_CUSTOM_MAIN)
set_source_files_properties(${tests}/catch_main.cpp PROPERTIES
    COMPILE_DEFINITIONS main=ebisu_test_main)
