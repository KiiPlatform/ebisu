# The sources and include directories of the small tests' suites that every
# platform runs, absolute, for tests/small_test/CMakeLists.txt and for the
# firmwares that build them elsewhere, as tests/esp32/small does: CMake's
# lists, without targets, which any CMake build can take. A file added to a
# suite here is built everywhere.
get_filename_component(_small_test ${CMAKE_CURRENT_LIST_DIR} ABSOLUTE)
get_filename_component(_small_test_ebisu ${CMAKE_CURRENT_LIST_DIR}/../.. ABSOLUTE)

set(small_test_core_sources
    ${_small_test}/core/clock_test.cpp
    ${_small_test}/core/http_date_test.cpp
    ${_small_test}/core/log_test.cpp
    ${_small_test}/core/mem_test.cpp
    ${_small_test}/core/retry_test.cpp
    ${_small_test}/core/str_test.cpp
    ${_small_test}/core/system_test.cpp
    ${_small_test}/core/time_test.cpp)
# The date's tests reach into core's private header.
set(small_test_core_includes ${_small_test_ebisu}/core/src)

set(small_test_khc_sources
    ${_small_test}/khc/chunk_size_line_test.cpp
    ${_small_test}/khc/deadline_test.cpp
    ${_small_test}/khc/early_response_test.cpp
    ${_small_test}/khc/sock_error_test.cpp
    ${_small_test}/khc/header_parser_test.cpp
    ${_small_test}/khc/http_date_test.cpp
    ${_small_test}/khc/http_interface_test.cpp
    ${_small_test}/khc/http_test.cpp
    ${_small_test}/khc/logger_test.cpp
    ${_small_test}/khc/request_body_test.cpp
    ${_small_test}/khc/reset_test.cpp
    ${_small_test}/khc/response_chunk_test.cpp
    ${_small_test}/khc/response_end_test.cpp
    ${_small_test}/khc/response_parse_test.cpp
    ${_small_test}/khc/response_test.cpp
    ${_small_test}/khc/state_trans_test.cpp
    ${_small_test}/khc/testtest.cpp)
# khc's tests reach into its private headers, and core's for the date.
set(small_test_khc_includes ${_small_test}/khc ${_small_test_ebisu}/khc/src
    ${_small_test_ebisu}/core/src)

set(small_test_kmqtt_sources ${_small_test}/kmqtt/kmqtt_test.cpp)
# kmqtt's tests reach into its private header.
set(small_test_kmqtt_includes ${_small_test_ebisu}/kmqtt/src)

# kii's, and its sessions', which a build without them leaves out.
set(small_test_kii_sources
    ${_small_test}/kii/clock_test.cpp
    ${_small_test}/kii/date_test.cpp
    ${_small_test}/kii/http_client_test.cpp
    ${_small_test}/kii/mqtt_connect_test.cpp
    ${_small_test}/kii/mqtt_messages_test.cpp
    ${_small_test}/kii/mqtt_state_test.cpp
    ${_small_test}/kii/mqtt_task_test.cpp
    ${_small_test}/kii/push_test.cpp
    ${_small_test}/kii/request_test.cpp
    ${_small_test}/kii/secrets_test.cpp
    ${_small_test}/kii/server_code_test.cpp
    ${_small_test}/kii/simple_test.cpp
    ${_small_test}/kii/thing_test.cpp)
set(small_test_kii_session_sources ${_small_test}/kii/session_test.cpp)
set(small_test_kii_includes ${_small_test}/kii ${_small_test_ebisu}/kii)

set(small_test_jkii_sources
    ${_small_test}/jkii/jkii_double_test.cpp
    ${_small_test}/jkii/jkii_escape_test.cpp
    ${_small_test}/jkii/jkii_find_test.cpp
    ${_small_test}/jkii/jkii_lines_test.cpp
    ${_small_test}/jkii/jkii_primitive_test.cpp
    ${_small_test}/jkii/jkii_read_test.cpp
    ${_small_test}/jkii/jkii_test.cpp
    ${_small_test}/jkii/jkii_unescape_test.cpp
    ${_small_test}/jkii/jkii_writer_test.cpp
    # An application's own coreJSON, beside jkii's.
    ${_small_test}/jkii/app_core_json_test.cpp
    ${_small_test_ebisu}/jkii/libs/coreJSON/core_json.c)
set(small_test_jkii_includes ${_small_test_ebisu}/jkii/libs/coreJSON)

# tio's, and its sessions', which a build without them leaves out.
set(small_test_tio_sources
    ${_small_test}/tio/command_parser_test.cpp
    ${_small_test}/tio/simple_test.cpp)
set(small_test_tio_session_sources ${_small_test}/tio/session_test.cpp)
set(small_test_tio_includes ${_small_test}/tio ${_small_test_ebisu}/tio)

# The system port's, platform's POSIX, Win32 or FreeRTOS port's.
set(small_test_system_sources ${_small_test}/system/system_test.cpp)
