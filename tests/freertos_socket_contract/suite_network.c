/* The suites' start, as firmware.h has it, on test_network.c's network:
   suite_start() brings it up, and suite_ready() waits for both its
   end-points. */
#include <FreeRTOS.h>
#include <semphr.h>

#include <FreeRTOS_IP.h>

#include "board.h"
#include "firmware.h"
#include "test_network.h"

/* Given once each end-point is up. */
static SemaphoreHandle_t network_up;

void suite_start(void)
{
    network_up = xSemaphoreCreateCounting(2, 0);
    if (network_up == NULL) {
        board_fatal("failed to make a semaphore");
    }
    test_network_add_interfaces();
    if (FreeRTOS_IPInit_Multi() != pdPASS) {
        board_fatal("failed to start the network");
    }
}

void suite_ready(void)
{
    for (int i = 0; i < 2; ++i) {
        if (xSemaphoreTake(network_up, pdMS_TO_TICKS(10000)) != pdTRUE) {
            board_fatal("the network didn't come up");
        }
    }
}

void vApplicationIPNetworkEventHook_Multi(eIPCallbackEvent_t event,
        struct xNetworkEndPoint* end_point)
{
    if (event == eNetworkUp) {
        test_network_end_point_up(end_point);
        xSemaphoreGive(network_up);
    }
}
