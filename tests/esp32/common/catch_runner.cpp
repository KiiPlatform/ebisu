/* app_main() for the firmwares here that run a Catch suite, such as
   tests/small_test's: it calls the firmware's esp32_suite_start(), reads the
   input, giving the firmware's esp32_suite_input() all but EBISU_TEST_ARGS,
   and runs the suite, in a task of its own, its stack too large for the main
   task's, with Catch's arguments --colour-mode none and those of
   EBISU_TEST_ARGS, separated by spaces, which tests/esp32/run_test.py
   gives. */
#include "catch_runner.h"

#include <cstdio>
#include <cstring>

#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

extern "C" {
#include "board.h"
#include "test_input.h"
}

/* Catch's main(), tests/catch_main.cpp's, renamed. */
int ebisu_test_main(int argc, char** argv);

/* The suite's stack, in bytes. */
#define SUITE_STACK (96 * 1024)
/* Catch's arguments beyond --colour-mode none, and room for them. */
#define MAX_ARGS 16
static char extra_args[256];

static void on_input(const char* name, const char* value, void* userdata)
{
    (void)userdata;
    if (std::strcmp(name, "EBISU_TEST_ARGS") == 0) {
        if (std::strlen(value) >= sizeof(extra_args)) {
            board_fatal("EBISU_TEST_ARGS is longer than %u bytes",
                    (unsigned)sizeof(extra_args) - 1);
        }
        std::strcpy(extra_args, value);
    } else {
        esp32_suite_input(name, value);
    }
}

/* For a firmware without one of its own. */
__attribute__((weak)) void esp32_suite_input(const char* name, const char* value)
{
    (void)name;
    (void)value;
}

static void run_suite(void* arg)
{
    (void)arg;
    char name[] = "esp32_test";
    char colour[] = "--colour-mode";
    char none[] = "none";
    char* argv[MAX_ARGS + 1] = { name, colour, none };
    int argc = 3;
    for (char* a = std::strtok(extra_args, " "); a != NULL; a = std::strtok(NULL, " ")) {
        if (argc == MAX_ARGS) {
            board_fatal("more than %d arguments", MAX_ARGS);
        }
        argv[argc++] = a;
    }
    argv[argc] = NULL;
    int failed = ebisu_test_main(argc, argv);
    std::printf("the suite's stack left unused: %u bytes; the least internal RAM free: %u "
            "bytes\n",
            (unsigned)uxTaskGetStackHighWaterMark(NULL),
            (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL));
    board_exit(failed == 0 ? 0 : 1);
}

extern "C" void app_main(void)
{
    board_init();
    esp32_suite_start();
    test_input_read(on_input, NULL);
    /* At the priority of the tests' tasks, ESP-IDF's pthreads, which
       sdkconfig.defaults sets to 1, above the idle tasks'. */
    if (xTaskCreatePinnedToCore(run_suite, "suite", SUITE_STACK, NULL, tskIDLE_PRIORITY + 1,
                NULL, 0) != pdPASS) {
        board_fatal("failed to make the suite's task");
    }
}
