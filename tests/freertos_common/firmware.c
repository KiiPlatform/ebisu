/* FreeRTOS's hooks and the board's interrupt, as every firmware of the tests
   has them, and their command line, over semihosting. */
#include <stdint.h>

#include <FreeRTOS.h>
#include <task.h>

#include "board.h"
#include "firmware.h"

void vApplicationStackOverflowHook(TaskHandle_t task, char* name)
{
    (void)task;
    board_fatal("stack overflow in task %s", name);
}

void vApplicationMallocFailedHook(void)
{
    board_fatal("out of memory");
}

/* The board's vector table has the Ethernet controller's interrupt, which a
   firmware with a driver for it, FreeRTOS-Plus-TCP's or lwIP's, handles.
   Nothing raises it in the others. */
__attribute__((weak)) void EthernetISR(void)
{
}

static int semihosting(int operation, const void* arguments)
{
    register int r0 __asm__("r0") = operation;
    register const void* r1 __asm__("r1") = arguments;
    __asm__ volatile("bkpt 0xab" : "+r"(r0) : "r"(r1) : "memory");
    return r0;
}

void firmware_command_line(char* line, size_t size)
{
    uintptr_t arguments[] = { (uintptr_t)line, size };
    if (semihosting(0x15, arguments) != 0) {
        board_fatal("no command line");
    }
}
