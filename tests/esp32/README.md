# The tests on ESP-IDF

Firmwares for the ESP32 Espressif's QEMU emulates, built with ESP-IDF, on
ebisu's ESP-IDF component, as an application takes it: see
[cmake/EbisuEspIdf.cmake](../../cmake/EbisuEspIdf.cmake). Each directory here
is an ESP-IDF project of one firmware, whose `main/idf_component.yml` takes
this checkout as the component ebisu, which has to be a directory named
`ebisu`, as ESP-IDF names a component by its directory.

- [run.sh](run.sh) builds one of them, merges the build into a flash image,
  and runs it. A configuration of a test is either a file of its directory,
  `sdkconfig.<name>`, on top of its `sdkconfig.defaults`, in a build of its
  own, `build/esp32-<test>-<name>`, or, without such a file, the CMake variable
  `EBISU_TEST_CONFIG`, such as the suite to build, in the test's one build,
  `build/esp32-<test>`, which then builds again only what the configuration
  changes.
- [run_test.py](run_test.py) runs a flash image in QEMU, prints its console,
  and exits with the firmware's status, which the firmware ends with a line
  "ebisu-test-exit: " and the status to say: there is no semihosting in
  Espressif's QEMU, for the firmware to exit it with, nor to read arguments and
  files with. A crash fails, and so does no such line within 300 seconds, or
  the `--seconds` a test's `run_test.args` gives. A firmware that asks, with a
  line "ebisu-test-input:", is given `NAME=value` lines on the console's input:
  `TIME`, the host's time of day, and the environment variables its
  `run_test.args` names with `--env`, never printed, as they may be secrets.
- [common/board_esp32.c](common/board_esp32.c) is the board of the FreeRTOS
  sample's [board.h](../../tio/freertos-sample/board/board.h), which the tests
  of [tests/freertos_common](../freertos_common) take: the console is ESP-IDF's
  stdout, the entropy the chip's random number generator, and the end of the
  program that line. [common/test_input.c](common/test_input.c) reads the
  input, and [common/catch_runner.cpp](common/catch_runner.cpp) runs a Catch
  suite that needs no network, after the firmware's `esp32_suite_start()`.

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

## The small tests

[small](small) builds a suite of [tests/small_test](../small_test), one of
those every platform runs, core, jkii, khc, kmqtt, kii or tio, or the system
suite, on the FreeRTOS port's system, the configuration `run.sh` gives it,
`EBISU_TEST_CONFIG`, with Catch, its sources and include directories as
[tests/small_test/suites.cmake](../small_test/suites.cmake) has them for
tests/small_test's CMake too. The libraries are the component's, as ESP-IDF
builds them by default: the suites of other builds, such as without sessions
or without `strtod()`, are left to the host and to
[tests/freertos_small](../freertos_small/README.md).

- **Files:** ESP-IDF has no working directory, and the suites open their
  files by paths relative to their directory: the suite's `data` is in a FAT
  partition, and the firmware wraps `fopen()`, at the link, to take a relative
  path there. khc's suite reads its responses from it, and writes one.
- **Tasks:** the tests' tasks are the C++ library's threads, over ESP-IDF's
  pthreads, at the suite's priority, as [tests/freertos_small](../freertos_small)
  has them: the tests that wait for one another by yielding would never let a
  task of a lower priority run, as ESP-IDF's pthreads, at 5, would the
  suite's, at 1.
- **Arguments:** Catch's, beyond `--colour-mode none`, are `EBISU_TEST_ARGS`'s,
  in the environment of `run.sh`, which `run_test.py` gives the firmware: `-d
  yes`, for instance, says each test case's duration as it ends.
- **Locales:** ESP-IDF's C library has only C's, so the tests that look for
  another are skipped, as in tests/freertos_small.

core's suite takes some 3 minutes, most of it its checks of every day to the
year 9999; the others a few seconds each.

```sh
tests/esp32/run.sh small core
EBISU_TEST_ARGS="-d yes" tests/esp32/run.sh small khc
```

## The lwIP socket's tests

[lwip](lwip) builds a suite of [tests/lwip](../lwip/README.md)'s, the
configuration `run.sh` gives it, `EBISU_TEST_CONFIG`: `lwip`, the lwIP socket's
and name servers' own, or `socket_contract` or `dns_contract`, what every
socket and every system's name servers do, on ESP-IDF's lwIP, as ESP-IDF
configures it, with the suites' peers on its loopback, as tests/lwip has them
on the host. ESP-IDF's network stack is started, and tests/lwip's
[lwip_test_net.cpp](../lwip/lwip_test_net.cpp) adds what its main adds on the
host: the interface that drops all it is given, and `server.test`, in lwIP's
local host list, which ESP-IDF leaves out, and the build defines,
`DNS_LOCAL_HOSTLIST`. ESP-IDF builds lwIP with `MEMP_MEM_MALLOC`, its pools from
the heap, so that lookups don't wait for one another's results, as with
tests/lwip's one: the sections that hold one for the socket to wait for are
left out. The tests' threads have 32 KB of stack, which the socket contract's
servers take, and there are up to 16 sockets.

```sh
tests/esp32/run.sh lwip socket_contract
```

## The large tests

[large](large) builds a suite of [tests/large_test](../large_test), khc, kii
or tio, the configuration `run.sh` gives it, `EBISU_TEST_CONFIG`, with Catch,
against the live application, as tests/large_test does on a host: `APP_ID`
and `DEFAULT_SITE` in the environment when the build is configured, and
`CLIENT_ID` and `CLIENT_SECRET` when it runs, which `run_test.py` gives the
firmware, with `CI`. Without the last two, the kii and tio suites stop rather
than skip.

- **The network** is the OpenCores Ethernet MAC QEMU emulates, brought up by
  ESP-IDF's `protocol_examples_common`, as the [ESP32
  sample](../../tio/esp32-sample/README.md) has it.
- **TLS** is the platform's socket, mbedTLS over lwIP, with the CA
  certificates of the [FreeRTOS sample's ca.pem](../../tio/freertos-sample/ca.pem),
  and mbedTLS's threading over ESP-IDF's pthreads. mbedTLS takes its memory
  from PSRAM, which QEMU emulates: from internal RAM, as ESP-IDF has it by
  default, tio's suite ran out for its handshakes, with the device's three
  connections and the test's own.
- **The board** of [tests/large_test's
  ltest_platform.h](../large_test/ltest_platform.h),
  [large/main/ltest_board.h](large/main/ltest_board.h): threads, mutexes and
  condition variables are the C++ library's, over ESP-IDF's pthreads, each
  thread with 32 KB of stack; the monotonic clock is `esp_timer`'s; and the
  time of day is the C library's, which the firmware sets to the host's
  `TIME`, as the tests take it from `time()` too.
- **The suite** runs in a task of its own, with 96 KB of stack, of which
  tio's suite takes the most, some 50 KB, made first, while internal RAM has
  the room in one piece, and the firmware says what it left, and the least RAM
  free. Catch's test cases register themselves, so the component is linked
  whole, `WHOLE_ARCHIVE`.
- **The partitions** have an application of 8 MB, of a 16 MB flash, for Catch.

```sh
APP_ID=... DEFAULT_SITE=... CLIENT_ID=... CLIENT_SECRET=... tests/esp32/run.sh large kii
```

## Running them

With ESP-IDF 5.5 or 6.1 set up, its `export.sh` sourced, and QEMU installed with
`idf_tools.py install qemu-xtensa`, as Espressif's `espressif/idf` images have
them, from the repository's root:

```sh
tests/esp32/run.sh freertos
tests/esp32/run.sh freertos hz100
```

CI runs them with ESP-IDF 5.5.5 and 6.1.1, in Espressif's images, the large
tests with the secrets, each suite once more if it fails, as the other large
tests are.
