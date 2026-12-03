# The tests on ESP-IDF

Firmwares for the ESP32 Espressif's QEMU emulates, built with ESP-IDF, on
ebisu's ESP-IDF component, as an application takes it: see
[cmake/EbisuEspIdf.cmake](../../cmake/EbisuEspIdf.cmake). Each directory here
is an ESP-IDF project of one firmware, whose `main/idf_component.yml` takes
this checkout as the component ebisu, which has to be a directory named
`ebisu`, as ESP-IDF names a component by its directory.

- [run.sh](run.sh) builds one of them, in `build/esp32-<test>[-<configuration>]`,
  merges the build into a flash image, and runs it.
- [run_test.py](run_test.py) runs a flash image in QEMU, prints its console,
  and exits with the firmware's status, which the firmware ends with a line
  "ebisu-test-exit: " and the status to say: there is no semihosting in
  Espressif's QEMU, for the firmware to exit it with, nor to read arguments and
  files with. A crash fails, and so does no such line within 300 seconds.
- [common/board_esp32.c](common/board_esp32.c) is the board of the FreeRTOS
  sample's [board.h](../../tio/freertos-sample/board/board.h), which the tests
  of [tests/freertos_common](../freertos_common) take: the console is ESP-IDF's
  stdout, the entropy the chip's random number generator, and the end of the
  program that line.

## The FreeRTOS port's tests

[freertos](freertos) builds [tests/freertos](../freertos/README.md)'s test of
[`ebisu_freertos.h`](../../platform/freertos/include/ebisu_freertos.h) on
ESP-IDF's FreeRTOS, V10.5.1 in ESP-IDF 5.5 and 6.1, with two cores, ticks of
32 bits, and static and dynamic allocation both. As on one core, but:

- the tasks of the test's own run on each core in turn, so that the clock's
  readers and the lock's counters run at once, and the test on the first core,
  whose tick interrupt alone counts the ticks, so that its critical sections,
  which take a spinlock of its own on ESP-IDF, keep the tick count from moving;
- stack depths are in bytes, ESP-IDF's `StackType_t`;
- the tick count starts 5 seconds before it overflows,
  `configINITIAL_TICK_COUNT`, defined for the whole build, as ESP-IDF takes a
  second or two in QEMU to start the application;
- a stack the heap can't hold is twice what the heap has free, ESP-IDF's
  `configTOTAL_HEAP_SIZE` being the linker's.

It is built at 1000 Hz, `sdkconfig.defaults`, and at 100 Hz, ESP-IDF's default,
`sdkconfig.hz100`.

## Running them

With ESP-IDF 5.5 or 6.1 set up, its `export.sh` sourced, and QEMU installed with
`idf_tools.py install qemu-xtensa`, as Espressif's `espressif/idf` images have
them, from the repository's root:

```sh
tests/esp32/run.sh freertos
tests/esp32/run.sh freertos hz100
```

CI runs them with ESP-IDF 5.5.5 and 6.1.1, in Espressif's images.
