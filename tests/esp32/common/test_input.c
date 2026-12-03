#include "test_input.h"

#include <stdio.h>
#include <string.h>

#include <driver/uart.h>
#include <driver/uart_vfs.h>

#include "board.h"

void test_input_read(test_input_line_t on_line, void* userdata)
{
    /* stdin reads the console's UART through its driver, so that a read
       waits for a line rather than finding nothing. */
    if (uart_driver_install(CONFIG_ESP_CONSOLE_UART_NUM, 1024, 0, 0, NULL, 0) != ESP_OK) {
        board_fatal("failed to install the console's UART driver");
    }
    uart_vfs_dev_use_driver(CONFIG_ESP_CONSOLE_UART_NUM);
    printf("ebisu-test-input:\n");
    fflush(stdout);
    char line[512];
    while (fgets(line, sizeof(line), stdin) != NULL) {
        line[strcspn(line, "\r\n")] = '\0';
        if (line[0] == '\0') {
            break;
        }
        char* equals = strchr(line, '=');
        if (equals != NULL) {
            *equals = '\0';
            on_line(line, equals + 1, userdata);
        }
        memset(line, 0, sizeof(line));
    }
    memset(line, 0, sizeof(line));
}
