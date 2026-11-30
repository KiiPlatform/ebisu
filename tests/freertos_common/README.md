# What the tests' firmwares share

The tests' firmwares for the MPS2 AN385 board QEMU emulates, a Cortex-M3, those
of [tests/freertos](../freertos/README.md),
[tests/freertos_small](../freertos_small/README.md),
[tests/freertos_large](../freertos_large/README.md),
[tests/freertos_tcp](../freertos_tcp/README.md) and
[tests/freertos_socket_contract](../freertos_socket_contract/README.md), share
what is here:

- [firmware.cmake](firmware.cmake), which each firmware's CMake includes
  before `project()`: the FreeRTOS sample's board, and its toolchain unless
  told otherwise; the kernel's releases, from [kernel.cmake](kernel.cmake),
  and FreeRTOS-Plus-TCP's, from [plus_tcp.cmake](plus_tcp.cmake), each
  checked against its hash; and functions for Catch2, as the suites run it
  there, for what runs a suite, for how a firmware is linked, and for the test
  that runs it in QEMU.
- [firmware.c](firmware.c): FreeRTOS's stack overflow and out of memory
  hooks, the board's Ethernet interrupt where no driver handles it, and the
  firmware's command line, over semihosting, as [firmware.h](firmware.h)
  has them.
- [suite_main.cpp](suite_main.cpp) and [syscalls.c](syscalls.c), for the
  firmwares that run a suite of Catch's: the suite's task, and the C
  library's calls, over semihosting, with librdimon. A firmware sets up what
  its suite needs with `suite_start()` and `suite_ready()`.
- [plus_tcp_hooks.c](plus_tcp_hooks.c): FreeRTOS-Plus-TCP's hooks of the
  application's, for the firmwares that have it.
- [check.h](check.h): the checks of the firmwares of C, which print a line for
  each that fails, and end the program with 1 if any did.
