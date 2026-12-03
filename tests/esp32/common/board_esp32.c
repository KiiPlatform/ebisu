/* The board of the FreeRTOS sample's board.h, for the tests' firmwares on
   ESP-IDF, in Espressif's QEMU: the console is the UART ESP-IDF's stdout
   writes to, the entropy the chip's random number generator, and the end of
   the program a line, "ebisu-test-exit: " and the status, which
   tests/esp32/run_test.py exits QEMU with, as there is no semihosting to exit
   it from the firmware. */
#include "board.h"

#include <stdarg.h>
#include <stdio.h>

#include <esp_random.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

void board_init(void)
{
}

void board_write(const char* data, size_t length)
{
    fwrite(data, 1, length, stdout);
    fflush(stdout);
}

int board_entropy(unsigned char* buffer, size_t length)
{
    esp_fill_random(buffer, length);
    return 0;
}

void board_exit(int status)
{
    printf("\nebisu-test-exit: %d\n", status == 0 ? 0 : 1);
    fflush(stdout);
    for (;;) {
        vTaskDelay(portMAX_DELAY);
    }
}

void board_fatal(const char* format, ...)
{
    va_list args;
    fputs("FATAL: ", stdout);
    va_start(args, format);
    vprintf(format, args);
    va_end(args);
    board_exit(1);
}
