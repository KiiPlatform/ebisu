/* What the tests' firmwares share, for the MPS2 AN385 board QEMU emulates:
   firmware.c's, and suite_main.cpp's for those that run a suite of Catch's. */
#ifndef EBISU_TEST_FIRMWARE_H
#define EBISU_TEST_FIRMWARE_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Puts the arguments QEMU is given with -semihosting-config arg=..., joined
   with spaces, in line, of size bytes, ended: SYS_GET_CMDLINE. Without them,
   the program ends. */
void firmware_command_line(char* line, size_t size);

/* What a suite's firmware sets up its suite with: suite_start() in main(),
   before the scheduler starts, and suite_ready() in the suite's task, before
   the suite runs. suite_main.cpp's do nothing, for a firmware without its
   own. */
void suite_start(void);
void suite_ready(void);

#ifdef __cplusplus
}
#endif

#endif /* EBISU_TEST_FIRMWARE_H */
