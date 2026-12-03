/* Runs a suite of tests/large_test on the ESP32 Espressif's QEMU emulates, on
   ebisu's ESP-IDF component: the network is the Ethernet ESP-IDF's
   protocol_examples_common brings up, as the ESP32 sample's, TLS the
   platform's socket, mbedTLS over lwIP, with the CA certificates of the
   FreeRTOS sample's ca.pem, and the environment, CLIENT_ID, CLIENT_SECRET and
   CI, and the system's time of day what tests/esp32/run_test.py gives, as the
   tests take it from time() too. The suite runs in a task of its own, its
   stack too large for the main task's, made first, while internal RAM has the
   room in one piece, which then waits for the network and the input. */
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/time.h>

#include "ltest_platform.h"

#include <esp_event.h>
#include <esp_heap_caps.h>
#include <esp_netif.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <nvs_flash.h>
#include <protocol_examples_common.h>

extern "C" {
#include "board.h"
#include "test_input.h"
}

/* ca.pem, with the NUL EMBED_TXTFILES ends it with. */
extern const char ca_pem_start[] asm("_binary_ca_pem_start");
extern const char ca_pem_end[] asm("_binary_ca_pem_end");

/* Catch's main(), tests/catch_main.cpp's, renamed. */
int ebisu_test_main(int argc, char** argv);

/* The suite's stack, in bytes: tio's, with picojson's parsing of the
   application's responses, takes some 50 KB. */
#define SUITE_STACK (96 * 1024)

/* Whether TIME was given. */
static bool time_given;
static TaskHandle_t suite_task;

/* The configuration every socket shares, set up from its options when the
   first socket is. */
bool ebisu::ltest::board_tls_init(ebisu_platform_tls_t* tls, ebisu_tls_options_t* options)
{
    options->ca = (const unsigned char*)ca_pem_start;
    options->ca_size = (size_t)(ca_pem_end - ca_pem_start);
    options->logger = sample_logger();
    long error = 0;
    if (!ebisu_platform_tls_init(tls, options, &error)) {
        board_fatal("failed to set up TLS: -0x%04lx", (unsigned long)-error);
    }
    return true;
}

/* TIME, the host's time of day in seconds, the system's, and the rest into
   the environment. */
static void on_input(const char* name, const char* value, void* userdata)
{
    (void)userdata;
    if (std::strcmp(name, "TIME") == 0) {
        struct timeval now = {};
        now.tv_sec = (time_t)std::strtoll(value, NULL, 10);
        if (settimeofday(&now, NULL) != 0) {
            board_fatal("failed to set the time of day");
        }
        time_given = true;
    } else if (setenv(name, value, 1) != 0) {
        board_fatal("failed to set the environment");
    }
}

static void run_suite(void* arg)
{
    (void)arg;
    /* Until app_main() has the network up, and the input. */
    (void)ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    char name[] = "large_test";
    char colour[] = "--colour-mode";
    char none[] = "none";
    char* argv[] = { name, colour, none, NULL };
    int failed = ebisu_test_main(3, argv);
    std::printf("the suite's stack left unused: %u bytes; the least internal RAM free: %u "
            "bytes, and PSRAM: %u\n",
            (unsigned)uxTaskGetStackHighWaterMark(NULL),
            (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
            (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM));
    board_exit(failed == 0 ? 0 : 1);
}

extern "C" void app_main(void)
{
    board_init();
    if (xTaskCreate(run_suite, "suite", SUITE_STACK, NULL, tskIDLE_PRIORITY + 2, &suite_task) !=
            pdPASS) {
        board_fatal("failed to make the suite's task");
    }
    ESP_ERROR_CHECK(nvs_flash_init());
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    ESP_ERROR_CHECK(example_connect());
    test_input_read(on_input, NULL);
    if (!time_given) {
        board_fatal("no TIME given");
    }
    std::printf("the time of day: %lld\n", (long long)time(NULL));
#ifndef EBISU_LTEST_SUITE_KHC
    /* Without them, the tests that need them would skip, and pass. */
    if (std::getenv("CLIENT_ID") == NULL || std::getenv("CLIENT_SECRET") == NULL) {
        board_fatal("no CLIENT_ID or CLIENT_SECRET given");
    }
#endif
    xTaskNotifyGive(suite_task);
}
