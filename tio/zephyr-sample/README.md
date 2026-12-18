# Zephyr sample

tio on [Zephyr](https://www.zephyrproject.org/), with what Zephyr has for it:
its TLS sockets, over its mbedTLS, its HTTP client and its MQTT library. The
thing onboards, uploads its state periodically, and logs the commands it
receives. It is built for the `qemu_x86` board, an x86 with an e1000 Ethernet
controller, and runs on a desktop in QEMU, whose user-mode networking reaches
the internet without privileges. CI runs it there against Kii Cloud.

- [src/main.c](src/main.c): sets tio up as the [ESP32
  sample](../esp32-sample/main/app_main.c) does, with the settings Kconfig
  is given, once Zephyr's network configuration has an address from DHCP. The
  buffers it gives tio, the request headers' and the HTTP and MQTT clients'
  among them, leave ebisu nothing to take from the heap but its tasks' threads.
- [Kconfig](Kconfig): the sample's settings, and before Zephyr 4.2 the time
  of day from SNTP; and [Kconfig.tls](Kconfig.tls),
  the mbedTLS options Kii Cloud's servers need, under their names in mbedTLS
  3.6, Zephyr's up to 4.3, and in mbedTLS 4, from Zephyr 4.4 on, which the
  [port's MQTT
  test](../../tests/zephyr_broker_test/run.sh) takes too.
- [prj.conf](prj.conf): the network, TLS, the HTTP client, the MQTT library,
  the threads ebisu's tasks run in, and ebisu.
- [boards/qemu_x86.conf](boards/qemu_x86.conf): QEMU's e1000 and its name server.
- [CMakeLists.txt](CMakeLists.txt): ebisu as a Zephyr module, from this
  checkout, and the CA certificates as an array.

The rest is ebisu's Zephyr module, [zephyr/](../../zephyr), and its port,
[platform/zephyr](../../platform/zephyr):

- [`ebisu_zephyr.h`](../../platform/zephyr/include/ebisu_zephyr.h): tasks,
  delays, the locks, the monotonic clock, a logger to Zephyr's logging, and
  sockets of plain TCP and of TLS over Zephyr's sockets. Each connection's
  `last_error` says why it failed, which the sample logs when onboarding fails;
- [`ebisu_zephyr_http.h`](../../platform/zephyr/include/ebisu_zephyr_http.h):
  ebisu's HTTP client, Zephyr's, which the handler and the updater send their
  requests with;
- [`ebisu_zephyr_mqtt.h`](../../platform/zephyr/include/ebisu_zephyr_mqtt.h):
  ebisu's MQTT client, Zephyr's MQTT library, over the port's sockets, which
  the handler receives commands with.

## The server's certificate

The server's certificate has to chain to one of the CA certificates of the
[FreeRTOS sample's ca.pem](../freertos-sample/ca.pem), Amazon Trust Services'
roots, which Kii Cloud's chain to, and be issued for the host. Zephyr's TLS
sockets check all of that, but not the validity periods: they would do so at
the system's time, which the board does not have. From Zephyr 4.2 on, with
`CONFIG_NET_SOCKETS_TLS_CERT_VERIFY_CALLBACK`, which the sample's Kconfig.tls
turns on, they hand ebisu's port each certificate in mbedTLS's verify
callback, and the port checks the dates there, during the handshake, at the
time an `ebisu_server_clock_t` keeps, which the device learns from the server.
Until the first response, the clock has only a floor, a time it is known not
to be earlier than, and only a certificate that expired before it can be told.
The [kii README](../../kii/README.md#the-time) describes the clock.

Zephyr 3.7's TLS sockets have no such callback: there the port can't take a
clock, and mbedTLS checks the dates at the system's time, with
`CONFIG_MBEDTLS_HAVE_TIME_DATE`, which `CONFIG_EBISU_SAMPLE_SNTP` sets, as the
sample starts, from an SNTP server, `CONFIG_EBISU_SAMPLE_SNTP_SERVER`,
pool.ntp.org by default; a device would take its vendor's. SNTP isn't
authenticated, so the sample ignores a time earlier than the clock's floor,
when ebisu's source was built less a week, or
`CONFIG_EBISU_SAMPLE_CLOCK_FLOOR` if later: such a time could make an expired
certificate valid again, and is taken as no time. Without a time of
day, mbedTLS takes the time for 1970 and refuses every certificate as not
yet valid; and without `CONFIG_MBEDTLS_HAVE_TIME_DATE`, the port refuses to
connect, the dates being uncheckable, as its mbedTLS port does.

## Randomness

TLS is only as secret as the random numbers its keys are made from. QEMU's x86
has no random number generator, so the board takes Zephyr's test one, which
is not random, and Zephyr warns that TLS is insecure. A device has to use its
own hardware random number generator, as Zephyr's driver for it gives it.

## Building

With Zephyr 3.7 or later, its SDK and west, as Zephyr's [Getting Started
Guide](https://docs.zephyrproject.org/latest/develop/getting_started/index.html)
sets them up, from the workspace's directory:

```sh
west build -b qemu_x86 -d build path/to/ebisu/tio/zephyr-sample
```

The settings, in [Kconfig](Kconfig), are those of the ESP32 sample's
menuconfig: the application's ID and host, the vendor thing ID and password the
thing onboards with, the thing type, the state it uploads, which has to match
how the application defines the thing type, how often, and the clock's floor.
`west build -t menuconfig` has them under "ebisu sample", or a file of them is
given with `-- -DEXTRA_CONF_FILE=...`:

```
CONFIG_EBISU_SAMPLE_VENDOR_THING_ID="..."
CONFIG_EBISU_SAMPLE_THING_PASSWORD="..."
```

## Running in QEMU

```sh
west build -d build -t run
```

That is QEMU's x86 emulator, `qemu-system-i386`, as Zephyr's run target has
it, with the e1000 on QEMU's user-mode network. Up to Zephyr 4.4, it needs
QEMU 7.0, the QEMU of SDK 0.16, from that SDK's host tools, whichever SDK
builds it. Up to 4.2, Zephyr's e1000 driver takes a frame received only for
the receiver's overrun, which later QEMUs, as Ubuntu's 8.2 or SDK 0.17's 10.0,
don't signal; and up to 4.4, it doesn't have the controller accept broadcast
frames, which QEMU 7.0 passes on anyway, and DHCP's replies are: either way it
gets no address, and nor does Zephyr's own DHCP sample. Zephyr 4.5's driver
works in either. Up to 4.2, that driver's one receive descriptor also loses
frames that come in a burst, which QEMU writes to it whether or not the driver
has taken the last; QEMU's network sends a lost frame again only seconds
after, and a connection whose SYN-ACK it lost can time out. CI patches 3.7's
and 4.2's driver with 4.3's queues,
[.github/zephyr/e1000-rx-queue.patch](../../.github/zephyr/e1000-rx-queue.patch),
from [zephyrproject-rtos/zephyr#93491](https://github.com/zephyrproject-rtos/zephyr/pull/93491):
`git apply` it in Zephyr's tree for the same.

[tests/samples/qemu_sample.py](../../tests/samples/qemu_sample.py) is how CI
runs it, with Zephyr 3.7, 4.2, 4.3 and 4.5:

- with Zephyr 3.7 and no time of day, `CONFIG_EBISU_SAMPLE_SNTP` off, the
  port has to refuse each connection, the dates being uncheckable;
- from Zephyr 4.2 on, with the clock's floor after Kii Cloud's certificate expires,
  the sample has to refuse the certificate, and its socket's `last_error` has
  to say so;
- against the application CI tests with, the sample onboards a thing of the
  run's own, its state reaches the thing's owner, and so does the result of a
  command the owner sends.

## On a device

The board's configuration is what changes: its network, Ethernet or Wi-Fi,
with its driver, and its random number generator, in a `boards/` file of the
board's own. The sample's stack sizes and heap fit QEMU's 32 MB; a device of
less memory takes smaller ones.

ebisu's module stays as it is.
