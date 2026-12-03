# ESP32 sample

tio on an ESP32, with [ESP-IDF](https://docs.espressif.com/projects/esp-idf/).
The thing onboards, uploads its state periodically, and logs the commands it
receives. It runs on a board over Wi-Fi, and in Espressif's QEMU over the
Ethernet QEMU emulates. CI runs it in QEMU against Kii Cloud.

- [main/app_main.c](main/app_main.c): sets up tio as the [Linux
  sample](../linux-sample/example.c) does, with its settings from `idf.py
  menuconfig`. The buffers it gives tio, the request headers' among them,
  leave ebisu nothing to take from the heap.
- [main/sample_log.c](main/sample_log.c): a logger that writes what ebisu's
  ports say to ESP-IDF's log.
- [main/idf_component.yml](main/idf_component.yml): ebisu, as
  [ebisu's ESP-IDF component](../../cmake/EbisuEspIdf.cmake), of this checkout.

The rest is ebisu's ports, which the component builds over ESP-IDF's FreeRTOS,
lwIP and mbedTLS:

- [`ebisu_freertos.h`](../../platform/freertos/include/ebisu_freertos.h): tasks,
  delays, the locks and the monotonic clock. ESP-IDF's FreeRTOS counts a
  task's stack in bytes;
- [`ebisu_platform_socket.h`](../../platform/platform_socket/include/ebisu_platform_socket.h):
  the connections, TLS with the [mbedTLS
  port](../../platform/mbedtls/include/ebisu_mbedtls.h) over the [lwIP
  port](../../platform/lwip/include/ebisu_lwip.h)'s TCP, set up from options.
  Each connection's `last_error` says why it failed, which the sample logs when
  onboarding fails.

ESP-IDF names a component of a project's by its directory, and
`main/idf_component.yml` takes this checkout, two directories up, as the
component ebisu: the checkout has to be a directory named `ebisu`, as `git
clone` names it.

## The server's certificate

The server's certificate has to chain to one of the CA certificates of the
[FreeRTOS sample's ca.pem](../freertos-sample/ca.pem), those Kii Cloud's
certificates chain to, which the firmware embeds, and be issued for the host.
The mbedTLS port checks its validity period itself, during the handshake, at
the time an `ebisu_server_clock_t` keeps, which the device learns from the
server, rather than at the system's time, which is 1970 on a device that has
not set it. Until the first response, the clock has only a floor, a time it is
known not to be earlier than, and only a certificate that expired before it can
be told. The [kii README](../../kii/README.md#the-time) describes the clock.

ESP-IDF's bundle of CA certificates is left out, by `sdkconfig.defaults`: it
checks certificates in mbedTLS's verify callback, which the mbedTLS port takes
for the dates. The connections share one TLS configuration from the handler's
and the updater's tasks, which mbedTLS's threading, on in `sdkconfig.defaults`,
makes safe.

## Building

With ESP-IDF 5.5 or 6.1 set up, from this directory:

```sh
idf.py set-target esp32
idf.py menuconfig    # "ebisu sample", and Wi-Fi under "Example Connection Configuration"
idf.py build flash monitor
```

Under "ebisu sample", set the application's ID and host, and the vendor thing
ID and password the thing onboards with. The state it uploads is JSON, its
traits' states by alias, and has to match how the application defines the
thing type.

ebisu's version header is generated from this repository's git history, as the
CMake build of the libraries does.

## Running in QEMU

QEMU has no Wi-Fi, but emulates an OpenCores Ethernet MAC, which
`sdkconfig.qemu` switches to, with the options of ESP-IDF 5's examples and of
6's. Its user-mode networking reaches the internet without privileges.

```sh
idf.py -B build-qemu -D SDKCONFIG=build-qemu/sdkconfig \
    -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.qemu" build
cd build-qemu
python -m esptool --chip esp32 merge_bin --fill-flash-size 4MB -o flash.bin @flash_args
qemu-system-xtensa -nographic -machine esp32 -m 4M \
    -drive file=flash.bin,if=mtd,format=raw -nic user,model=open_eth
```

[tests/samples/qemu_sample.py](../../tests/samples/qemu_sample.py) is how CI runs
it, with ESP-IDF 5.5 and with 6.1:

- with the clock's floor after Kii Cloud's certificate expires, the sample has
  to refuse the certificate, and its socket's `last_error` has to say so;
- against the application CI tests with, the sample onboards a thing of the
  run's own, its state reaches the thing's owner, and so does the result of a
  command the owner sends.
