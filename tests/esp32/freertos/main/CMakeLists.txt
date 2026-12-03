# The test, tests/freertos's, with tests/freertos_common's checks, on the board
# of tests/esp32/common, for the FreeRTOS sample's board.h. ebisu is required
# as idf_component.yml has it.
get_filename_component(tests ${CMAKE_CURRENT_LIST_DIR}/../../.. ABSOLUTE)
idf_component_register(
    SRCS ${tests}/freertos/freertos_port_test.c ${tests}/esp32/common/board_esp32.c
    INCLUDE_DIRS ${tests}/freertos_common ${tests}/../tio/freertos-sample/board
    REQUIRES esp_hw_support)
# What tests/freertos's configurations differ in, as ESP-IDF's FreeRTOS has it.
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    TEST_TICK_BITS=32 TEST_TICK_RATE_HZ=CONFIG_FREERTOS_HZ
    TEST_STATIC=1 TEST_DYNAMIC=1 TEST_SUSPEND=1)
