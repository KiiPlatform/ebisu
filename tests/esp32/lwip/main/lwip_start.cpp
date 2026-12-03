/* What tests/lwip's suites take of the board here, before
   common/catch_runner.cpp runs them: ESP-IDF's lwIP, started by esp_netif,
   with tests/lwip's interface that drops all it is given and its name,
   server.test, as tests/lwip's own main adds them. */
#include "catch_runner.h"
#include "lwip_test.h"

#include <esp_netif.h>

extern "C" {
#include "board.h"
}

void esp32_suite_start(void)
{
    if (esp_netif_init() != ESP_OK) {
        board_fatal("failed to start lwIP");
    }
    lwip_test_add_interfaces();
}
