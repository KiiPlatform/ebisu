/* Runs a suite of Catch's in a FreeRTOS task, with the arguments QEMU has for
   it, and ends the program with its status: the suites of tests/small_test
   and tests/large_test, as tests/freertos_small, tests/freertos_socket_contract
   and tests/freertos_large build them. A firmware sets up what its suite needs
   with suite_start() and suite_ready(), as firmware.h has them. */
#include <cstdint>
#include <cstdio>
#include <cstring>

#include <FreeRTOS.h>
#include <task.h>

#include "catch_amalgamated.hpp"

extern "C" {
#include "board.h"
#include "firmware.h"
/* librdimon's: stdin, stdout and stderr, over semihosting. */
void initialise_monitor_handles(void);
}

/* The suite's main(), as Catch has it, which CMakeLists.txt renames. */
int ebisu_test_main(int argc, char* argv[]);

/* 256 KB, in words of StackType_t: Catch's frames and the tests', some with
   buffers of 16 KB. A word less before V10, whose stack depth has 16 bits. */
#if tskKERNEL_VERSION_MAJOR < 10
#define SUITE_STACK 0xffffu
#else
#define SUITE_STACK (256 * 1024 / sizeof(StackType_t))
#endif
/* Above the idle task's, by 1 unless the firmware says otherwise. */
#ifndef SUITE_PRIORITY_ABOVE_IDLE
#define SUITE_PRIORITY_ABOVE_IDLE 1
#endif
#define MAX_ARGUMENTS 16

extern "C" __attribute__((weak)) void suite_start(void)
{
}

extern "C" __attribute__((weak)) void suite_ready(void)
{
}

static void run_suite(void* parameter)
{
    static char line[1024];
    static char* argv[MAX_ARGUMENTS + 1];
    (void)parameter;
    firmware_command_line(line, sizeof(line));
    int argc = 0;
    for (char* word = strtok(line, " "); word != NULL; word = strtok(NULL, " ")) {
        if (argc == MAX_ARGUMENTS) {
            board_fatal("more than %d arguments", MAX_ARGUMENTS);
        }
        argv[argc++] = word;
    }
    argv[argc] = NULL;

    suite_ready();

    /* Catch fails a run without a test case, as a suite's would be whose
       constructors didn't register any: this says why. */
    if (Catch::getRegistryHub().getTestCaseRegistry().getAllTests().empty()) {
        board_fatal("%s has no test cases", argv[0]);
    }
    int failed = ebisu_test_main(argc, argv);
    std::printf("%s: %lu bytes of its task's stack never used\n", argv[0],
            (unsigned long)(uxTaskGetStackHighWaterMark(NULL) * sizeof(StackType_t)));
    std::fflush(stdout);
    std::fflush(stderr);
    board_exit(failed == 0 ? 0 : 1);
}

int main()
{
    board_init();
    initialise_monitor_handles();
    suite_start();
    if (xTaskCreate(run_suite, "suite", SUITE_STACK, NULL,
            tskIDLE_PRIORITY + SUITE_PRIORITY_ABOVE_IDLE, NULL) != pdPASS) {
        board_fatal("failed to make the suite's task");
    }
    vTaskStartScheduler();
    board_fatal("failed to start the scheduler");
}
