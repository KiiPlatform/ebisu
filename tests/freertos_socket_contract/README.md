# What every socket does, on FreeRTOS-Plus-TCP

The suites that every socket and every system's name servers pass,
[`socket_contract`](../small_test/socket_contract/socket_contract_test.cpp) and
[`dns_contract`](../small_test/dns_contract/dns_contract_test.cpp), run on
[`ebisu_freertos_tcp.h`](../../platform/freertos/include/ebisu_freertos_tcp.h):
FreeRTOS-Plus-TCP's socket, and its name servers. Each is built as a firmware
for the MPS2 AN385 board QEMU emulates, a Cortex-M3, that runs it in a FreeRTOS
task. The suites' peers and name servers are on FreeRTOS-Plus-TCP's sockets
too, in tasks of the same firmware, as the
[lwIP suites](../lwip/README.md) have theirs on lwIP's.
[`tests/test_sockets.h`](../test_sockets.h) has them over FreeRTOS-Plus-TCP, and
[`tests/test_tasks.h`](../test_tasks.h) has their tasks, locks and clock as
FreeRTOS's, as newlib's C++ library has no threads.

FreeRTOS-Plus-TCP has two interfaces of the suites' own,
[test_network.c](test_network.c), its network interface as an application's,
which [suite_network.c](suite_network.c) brings up before the suite runs, as
[tests/freertos_common](../freertos_common/README.md) runs it. FreeRTOS's
configuration is tests/freertos_tcp's, and FreeRTOS-Plus-TCP's is too, with
what [config/FreeRTOSIPConfig.h](config/FreeRTOSIPConfig.h) changes for the
suites:

- a **loopback**, at 127.0.0.1, which the peers and the name servers are on,
  and whose end-point asks 127.0.0.1 for names. It sends each frame back as
  received, to the end-point's own MAC address, and ARP's entry for 127.0.0.1
  is that address from when the end-point comes up. FreeRTOS-Plus-TCP's own
  loopback interface, on V4.2.6, has ARP send frames to 127.0.0.1 to an address
  of nothing, and without an entry, V4.2.6 sends an ARP request in place of the
  first UDP datagram, and V4.4.2 holds the first packet it receives from the
  address until ARP has an answer;
- one that **drops** all it is given, at 10.255.0.1/24, for a host that doesn't
  answer, 10.255.0.2: FreeRTOS-Plus-TCP resets a connection to a listener
  whose queue is full rather than leave it unanswered.

FreeRTOS-Plus-TCP's close of a connection sends no reset, even one it hasn't
shut down: the peer learns of the close only from what it sends next. A peer
that resets the connection has test_network.c make a reset as
FreeRTOS-Plus-TCP makes those it answers with, from the peer's end, where the
client's next byte would be, and give it to the IP task as the loopback gives
it what it receives.

What the suites can't have on FreeRTOS:

- **Signals**: the socket suite's case of a timeout that signals come in.
- **IPv6**: FreeRTOS-Plus-TCP's IPv6 build is tested, its end-points IPv4
  still, as in [tests/freertos_tcp](../freertos_tcp/README.md).

FreeRTOS-Kernel and FreeRTOS-Plus-TCP are built with their own CMake and ebisu
with its own, as an application builds them, with the kernels and
FreeRTOS-Plus-TCP's of tests/freertos_tcp: FreeRTOS LTS 202406's, the oldest
the socket supports, and the latest. CTest runs each firmware in QEMU, which
ends with 0 if all its test cases passed, as Catch's console reporter has them.

## Running

With CMake, the Arm GNU toolchain, newlib and its C++ library, and QEMU (on
Ubuntu, `cmake gcc-arm-none-eabi libnewlib-arm-none-eabi
libstdc++-arm-none-eabi-newlib qemu-system-arm`), from the repository's root:

```sh
tests/freertos_socket_contract/run.sh V11.1.0 V4.2.6
tests/freertos_socket_contract/run.sh V11.3.3 V4.4.2
tests/freertos_socket_contract/run.sh V11.3.3 V4.4.2 ipv6
```

which builds in `build/freertos_socket_contract-<versions>`, and writes CTest's
JUnit report in `test-results/junit`. To give a suite Catch's arguments, such
as `-s` for each assertion, run it in QEMU, each argument an `arg=`, without
spaces, as semihosting joins them with spaces:

```sh
qemu-system-arm -machine mps2-an385 -cpu cortex-m3 -display none -monitor none \
    -serial stdio -semihosting-config enable=on,target=native,arg=freertos_socket_contract,arg=--colour-mode,arg=none,arg=-s \
    -kernel build/freertos_socket_contract-V11.3.3-V4.4.2/freertos_socket_contract.elf
```
