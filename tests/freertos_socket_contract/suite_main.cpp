/* Runs a suite of tests/small_test that tests a socket, or a system's name
   servers, on FreeRTOS-Plus-TCP, in a FreeRTOS task, with the arguments QEMU
   has for it, once the network of test_network.h is up, and ends the program
   with its status. */
#include <cstdint>
#include <cstdio>
#include <cstring>

#include <FreeRTOS.h>
#include <semphr.h>
#include <task.h>

#include <FreeRTOS_IP.h>

#include "catch_amalgamated.hpp"
#include "test_network.h"

extern "C" {
#include "board.h"
/* librdimon's: stdin, stdout and stderr, over semihosting. */
void initialise_monitor_handles(void);
}

/* The suite's main(), as Catch has it, which CMakeLists.txt renames. */
int ebisu_test_main(int argc, char* argv[]);

/* 256 KB, in words of StackType_t: Catch's frames and the suites' take tens of
   kilobytes. */
#define SUITE_STACK (256 * 1024 / sizeof(StackType_t))
#define MAX_ARGUMENTS 16

/* Given once each end-point is up. */
static SemaphoreHandle_t network_up;

/* SYS_GET_CMDLINE: the arguments QEMU is given with -semihosting-config
   arg=..., joined with spaces. */
static int semihosting(int operation, const void* arguments)
{
    register int r0 __asm__("r0") = operation;
    register const void* r1 __asm__("r1") = arguments;
    __asm__ volatile("bkpt 0xab" : "+r"(r0) : "r"(r1) : "memory");
    return r0;
}

static void run_suite(void* parameter)
{
    static char line[1024];
    static char* argv[MAX_ARGUMENTS + 1];
    (void)parameter;
    for (int i = 0; i < 2; ++i) {
        if (xSemaphoreTake(network_up, pdMS_TO_TICKS(10000)) != pdTRUE) {
            board_fatal("the network didn't come up");
        }
    }
    uintptr_t arguments[] = { (uintptr_t)line, sizeof(line) };
    if (semihosting(0x15, arguments) != 0) {
        board_fatal("no command line");
    }
    int argc = 0;
    for (char* word = strtok(line, " "); word != NULL; word = strtok(NULL, " ")) {
        if (argc == MAX_ARGUMENTS) {
            board_fatal("more than %d arguments", MAX_ARGUMENTS);
        }
        argv[argc++] = word;
    }
    argv[argc] = NULL;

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
    network_up = xSemaphoreCreateCounting(2, 0);
    if (network_up == NULL) {
        board_fatal("failed to make a semaphore");
    }
    test_network_add_interfaces();
    if (FreeRTOS_IPInit_Multi() != pdPASS) {
        board_fatal("failed to start the network");
    }
    if (xTaskCreate(run_suite, "suite", SUITE_STACK, NULL, 1, NULL) != pdPASS) {
        board_fatal("failed to make the suite's task");
    }
    vTaskStartScheduler();
    board_fatal("failed to start the scheduler");
}

extern "C" void vApplicationIPNetworkEventHook_Multi(eIPCallbackEvent_t event,
        struct xNetworkEndPoint* end_point)
{
    if (event == eNetworkUp) {
        test_network_end_point_up(end_point);
        xSemaphoreGive(network_up);
    }
}

#if ipconfigUSE_LLMNR != 0
extern "C" BaseType_t xApplicationDNSQueryHook_Multi(struct xNetworkEndPoint* end_point,
        const char* name)
{
    (void)end_point;
    (void)name;
    return pdFALSE;
}
#endif

/* FreeRTOS-Plus-TCP's, from the board's entropy, as the sample's. */
extern "C" BaseType_t xApplicationGetRandomNumber(uint32_t* number)
{
    return board_entropy((unsigned char*)number, sizeof(*number)) == 0 ? pdTRUE : pdFALSE;
}

extern "C" uint32_t ulApplicationGetNextSequenceNumber(uint32_t source_address,
        uint16_t source_port, uint32_t destination_address, uint16_t destination_port)
{
    (void)source_address;
    (void)source_port;
    (void)destination_address;
    (void)destination_port;
    uint32_t number = 0;
    board_entropy((unsigned char*)&number, sizeof(number));
    return number;
}

extern "C" void vApplicationStackOverflowHook(TaskHandle_t task, char* name)
{
    (void)task;
    board_fatal("stack overflow in task %s", name);
}

extern "C" void vApplicationMallocFailedHook(void)
{
    board_fatal("out of memory");
}

/* The board's vector table has the Ethernet controller's interrupt, which
   nothing raises here. */
extern "C" void EthernetISR(void)
{
}
