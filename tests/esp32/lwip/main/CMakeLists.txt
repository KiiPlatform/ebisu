# The suite, EBISU_TEST_CONFIG, with Catch, common/catch_runner.cpp, which
# runs it, and lwip_start.cpp. ebisu is required as idf_component.yml has it.
get_filename_component(ebisu ${CMAKE_CURRENT_LIST_DIR}/../../../.. ABSOLUTE)
set(tests ${ebisu}/tests)
set(suite ${EBISU_TEST_CONFIG})
set(srcs
    lwip_start.cpp
    ${tests}/lwip/lwip_test_net.cpp
    ${tests}/catch_amalgamated.cpp
    ${tests}/catch_main.cpp
    ${tests}/esp32/common/board_esp32.c
    ${tests}/esp32/common/catch_runner.cpp
    ${tests}/esp32/common/test_input.c)
set(includes . ${tests} ${tests}/lwip ${tests}/esp32/common ${ebisu}/tio/freertos-sample/board)
if(suite STREQUAL "lwip")
    list(APPEND srcs ${tests}/lwip/lwip_tcp_test.cpp ${tests}/lwip/lwip_dns_test.cpp)
elseif(suite STREQUAL "socket_contract")
    list(APPEND srcs ${tests}/small_test/socket_contract/socket_contract_test.cpp)
elseif(suite STREQUAL "dns_contract")
    list(APPEND srcs ${tests}/small_test/dns_contract/dns_contract_test.cpp)
elseif(NOT CMAKE_BUILD_EARLY_EXPANSION)
    message(FATAL_ERROR "No suite ${suite}: EBISU_TEST_CONFIG is one of lwip, "
        "socket_contract and dns_contract")
endif()
idf_component_register(
    SRCS ${srcs}
    INCLUDE_DIRS ${includes}
    REQUIRES esp_driver_uart esp_netif lwip
    # The test cases register themselves: nothing else refers to their files.
    WHOLE_ARCHIVE)
if(CMAKE_BUILD_EARLY_EXPANSION)
    return()
endif()
# The suites' peers on tests/test_sockets.h's sockets, lwIP's.
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    EBISU_TEST_SOCKET_LWIP CATCH_CONFIG_NO_POSIX_SIGNALS)
set_source_files_properties(${tests}/catch_amalgamated.cpp PROPERTIES
    COMPILE_DEFINITIONS CATCH_AMALGAMATED_CUSTOM_MAIN)
set_source_files_properties(${tests}/catch_main.cpp PROPERTIES
    COMPILE_DEFINITIONS main=ebisu_test_main)
