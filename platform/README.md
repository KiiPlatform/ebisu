# platform {#platform_readme}

`platform` holds the ports: the abstractions of
[core](https://github.com/KiiPlatform/ebisu/blob/master/core/README.md), its
sockets, system and locks, implemented for a kind of system each, from what
that system provides. It also holds loggers, for where a port's diagnostics
and an application's own messages go, and a probe of the name servers, for a
lookup not to wait for ones that don't answer.

## Ports

Implementations for a kind of system, each a static library of its own, built
where what it needs is found, which links `libebisu_core`. Link one with
`libebisu_tio`, `libebisu_kii` or `libebisu_khc`, or by itself: a port's socket
connects an application to a server of its own too, as
[a socket on its own](#socket_on_its_own) shows.

Each system also makes locks of its port's kind, for
`ebisu_system_lock_create()`, so code given only the system can have one. The
POSIX and Win32 systems take them from the heap, with `malloc()`. The FreeRTOS
one takes them from FreeRTOS's heap, with `configSUPPORT_DYNAMIC_ALLOCATION`
from V9 on, and makes none without it.

The POSIX and Win32 systems give the time of day as a clock too, for
`ebisu_system_clock()`, the same one each time: the time the system has, which
a TLS port checks the server's certificate at once set with its
`*_socket_set_clock()`. One earlier than the library's source, a time the
system has not set, is a lower bound, against which a certificate is refused
only if it expired before it. FreeRTOS keeps no time of day, so its system
gives the clock the application keeps and sets on it, if any: on a board
without a real-time clock, an `ebisu_server_clock_t`, which takes the time
servers state, or a time source of the application's gives it, or else a clock
of the application's own, as the
[kii README](https://github.com/KiiPlatform/ebisu/blob/master/kii/README.md#the-time) describes.

- **POSIX** (`ebisu_posix.h`, library `ebisu_posix`): `ebisu_posix_system()`,
  whose tasks are detached threads, whose delays are `nanosleep()` and whose
  monotonic clock is `CLOCK_BOOTTIME`, which keeps counting while Linux is
  suspended, or `CLOCK_MONOTONIC` where there is none, `ebisu_posix_lock_t`, a pthread
  mutex, and `ebisu_posix_tcp_socket_t`, plain TCP over a blocking BSD socket,
  for a server without TLS: an MQTT broker's port with
  `kii_enable_insecure_mqtt()`, or a server an application talks to in a
  protocol of its own. Nothing it sends is encrypted. It looks the
  host up and connects as the OpenSSL port's socket does, with the same code,
  and a lookup thread of its own for a host and port. A send to a peer that
  has gone fails, with `MSG_NOSIGNAL`, or `SO_NOSIGPIPE` where send() has no
  such flag, rather than raise `SIGPIPE`. Its `last_error` says why an
  operation failed, which also goes to the logger set with
  `ebisu_posix_tcp_socket_set_logger()`, if any, unless it is built with
  `-DEBISU_LOG=OFF`, and its `recv_wait` waits with `poll()`. Needs POSIX
  threads.
- **OpenSSL** (`ebisu_openssl.h`, library `ebisu_openssl`):
  `ebisu_openssl_socket_t`, TLS 1.2 or later over a blocking BSD socket,
  taking in TLS 1.2 only suites with forward secrecy and authenticated
  encryption, Mozilla's intermediate list, and checking the
  server's certificate at an `ebisu_clock_t`'s time. It looks the host up with
  `getaddrinfo()` and tries each of its addresses, IPv6 and IPv4, both within
  its connect timeout. A lookup the timeout cuts short goes on on a thread of
  its own, which later connects to the same host and port wait for rather than
  look it up again. Its connections share one
  `SSL_CTX`: the system's CA certificates, or those of an
  `ebisu_openssl_tls_t` set up with a CA file or directory, for a device
  without the system's. The `SSL_CTX` keeps the TLS sessions of the last
  connections to a few hosts, and a connection offers the server the one for its
  host and port to resume, which saves most of the handshake when the server
  takes it. A resumed connection checks no certificate, so a session is offered
  for an hour after the full handshake that checked the server's, or for as
  long as `ebisu_openssl_tls_set_session_lifetime()` sets. A send to a peer that has gone fails rather than raise `SIGPIPE`,
  as the POSIX TCP socket's does: OpenSSL writes with `write()`, so the socket
  sets `SO_NOSIGPIPE` where there is one, and elsewhere blocks the signal on
  the calling thread for the length of each call and takes off the one the
  call raised, leaving the application's handler, its mask and any `SIGPIPE`
  pending before as they were. Its `last_error` says why an operation failed, which also goes to
  the logger set with `ebisu_openssl_socket_set_logger()`, if any, unless it is
  built with `-DEBISU_LOG=OFF`, and its `recv_wait` waits with `poll()`, after
  what OpenSSL has decrypted. `ebisu_openssl_socket_get_protocol()` and
  `ebisu_openssl_socket_get_cipher()` give the TLS version and cipher suite a
  connection negotiated, as OpenSSL names them. Needs OpenSSL 1.0.2 or later,
  and POSIX threads.
- **Win32** (`ebisu_win32.h`, library `ebisu_win32`): `ebisu_win32_system()`,
  whose tasks are threads of their own, made with `_beginthreadex()`, whose
  delays are `Sleep()` and whose monotonic clock is `GetTickCount64()`,
  `ebisu_win32_lock_t`, an SRWLOCK, and `ebisu_win32_tcp_socket_t`, plain TCP
  over Winsock 2, for a server without TLS. Nothing it sends is encrypted. It
  looks the host up and connects as the Schannel port's socket does, with the
  same code, and waits for a receive with `select()`, as it does too. Its
  `last_error` and logger are as the Schannel port's. Needs only what Windows
  provides, `ws2_32`, which it links.
- **Schannel** (`ebisu_schannel.h`, library `ebisu_schannel`):
  `ebisu_schannel_socket_t`, TLS over Winsock 2 with Schannel, through SSPI,
  checking the server's certificate itself with crypt32, at an
  `ebisu_clock_t`'s time: a chain to a root in the Windows root store, valid
  for server authentication, issued for the host. It looks the host up with
  `GetAddrInfoExW()` and tries each of its addresses, IPv6 and IPv4, both
  within its connect timeout, and cancels a lookup the timeout cuts short. It
  drives Schannel itself, keeping what it has received but not yet returned,
  and waits for a receive with `select()`, so that a timeout leaves the
  connection usable, as its `recv_wait` waits too. Its `last_error` says why
  an operation failed, which also goes to the logger set with
  `ebisu_schannel_socket_set_logger()`, if any, unless it is built with
  `-DEBISU_LOG=OFF`. `ebisu_schannel_socket_get_protocol()` and
  `ebisu_schannel_socket_get_cipher()` give the TLS version and cipher suite a
  connection negotiated, the suite by its standard name from Windows 10 on.
  Its sockets share one credentials handle, which Schannel resumes TLS sessions
  with: a connection offers the server the session of an earlier one to the
  same host, and the server's certificate is checked all the same, resumed or
  not. Needs Windows 8 or later, and only what it provides,
  `ws2_32`, `secur32` and `crypt32`, which it links.

- **FreeRTOS** (`ebisu_freertos.h`, library `ebisu_freertos`):
  `ebisu_freertos_system_t`, whose tasks are FreeRTOS tasks of the stack depth
  and priority it is initialized with, made with `xTaskCreate()`, whose delays
  are `vTaskDelay()`, for at least the time asked for, whose monotonic clock
  is the tick count with the times it has overflowed, which doesn't wrap, and
  whose clock is the one the application sets with
  `ebisu_freertos_system_set_clock()`, and `ebisu_freertos_lock_t`, a FreeRTOS
  mutex, in the lock itself with `configSUPPORT_STATIC_ALLOCATION`, and
  waiting past `portMAX_DELAY` without `INCLUDE_vTaskSuspend`. Built where the
  application's CMake build has FreeRTOS-Kernel's own target,
  `freertos_kernel`, which adding the kernel's directory before ebisu's makes,
  with the application's `FreeRTOSConfig.h`, and not installed, as the kernel
  isn't. A kernel before V11, which has no CMake build of its own, is a
  library of its sources the application's build names `freertos_kernel`, as
  [tests/freertos](https://github.com/KiiPlatform/ebisu/blob/master/tests/freertos/CMakeLists.txt)
  makes one, or a build without CMake compiles `ebisu_freertos.c` with the
  kernel. Needs FreeRTOS-Kernel V8.1.2 or later, `configUSE_MUTEXES` and
  `INCLUDE_vTaskDelay`, and for tasks `INCLUDE_vTaskDelete` and the heap,
  which a kernel before V9 makes everything from and V9 on with
  `configSUPPORT_DYNAMIC_ALLOCATION`, without which the system has none to
  make. With
  newlib, it needs `configUSE_NEWLIB_REENTRANT` too, but for jkii built with
  `EBISU_NO_STRTOD`: newlib's `strtod()`, which jkii reads doubles with, works
  in the calling task's newlib state, and the handler's and the updater's tasks
  parse JSON at once.
- **FreeRTOS-Plus-TCP** (`ebisu_freertos_tcp.h`, library `ebisu_freertos_tcp`):
  `ebisu_freertos_tcp_socket_t`, plain TCP over FreeRTOS-Plus-TCP, for TLS over
  it with the mbedTLS port's socket, or for a server without TLS. Nothing it
  sends itself is encrypted. It connects to an address as written, IPv4, or
  IPv6 with `ipconfigUSE_IPv6`, or looks a name up with
  `FreeRTOS_getaddrinfo()`, IPv6 too with `ipconfigUSE_IPv6`, and tries each
  address within its connect timeout: the lookup takes as long as
  FreeRTOS-Plus-TCP's DNS client does. A receive that times out leaves the
  connection as it was, a peer that closes or resets it is the end of the
  stream, and `recv_wait` waits with a receive that peeks.
  Its `last_error` says why an operation failed, with FreeRTOS-Plus-TCP's
  error, which also goes to the logger set with
  `ebisu_freertos_tcp_socket_set_logger()`, if any, unless it is built with
  `-DEBISU_LOG=OFF`. `ebisu_freertos_tcp_dns()` has FreeRTOS-Plus-TCP's name
  servers for the DNS probe, below. Built where the application's build has
  FreeRTOS-Plus-TCP's own target, `freertos_plus_tcp`, as well as the
  kernel's, with its `FreeRTOSIPConfig.h`, and not installed. Needs
  FreeRTOS-Plus-TCP V4.2 or later, that of FreeRTOS LTS 202406,
  `ipconfigUSE_TCP` and `ipconfigUSE_DNS`.
- **lwIP** (`ebisu_lwip.h`, library `ebisu_lwip`): `ebisu_lwip_tcp_socket_t`,
  plain TCP over lwIP's sockets, the TCP/IP stack of many vendors' SDKs, for
  TLS over it with the mbedTLS port's socket, or for a server without TLS.
  Nothing it sends itself is encrypted. It looks the host up with
  `lwip_getaddrinfo()`, which takes an address as written as it is, and gives
  a name's first address only, of the family `LWIP_DNS_ADDRTYPE_DEFAULT` puts
  first, which it connects to without blocking, within its connect timeout:
  the lookup takes as long as lwIP's DNS client does. A receive that times out
  leaves the connection as it was, a peer that closes it is the end of the
  stream and one that resets it a failure. It waits for a connection and
  for `recv_wait` with `lwip_select()`, or `lwip_poll()` where lwIP 2.1 or
  later is built without select, and sets its timeouts as lwIP takes them:
  an int of milliseconds in lwIP 1.4, and as `LWIP_SO_SNDRCVTIMEO_NONSTANDARD`
  says from 2.0 on. Keepalive and
  `TCP_NODELAY` are as the POSIX socket's, below. Its `last_error` says why an
  operation failed, with lwIP's errno, or `lwip_getaddrinfo()`'s error for a
  lookup, which also goes to the logger set with
  `ebisu_lwip_tcp_socket_set_logger()`, if any, unless it is built with
  `-DEBISU_LOG=OFF`. `ebisu_lwip_dns()` has the name servers lwIP's DNS client
  asks, for the DNS probe, below. Built where the application's build has
  lwIP's core target, `lwipcore`, as including lwIP's `src/Filelists.cmake`
  makes it from 2.1 on, with lwIP's include directories and definitions in
  `LWIP_INCLUDE_DIRS` and `LWIP_DEFINITIONS`, as lwIP's CMake takes them, and
  not installed: lwIP 1.4's include directories are its `src/include` and
  `src/include/ipv4`. A build without CMake, as many vendors' SDKs are,
  compiles `ebisu_lwip_tcp.c` with lwIP's headers and the application's
  `lwipopts.h`. Needs lwIP 1.4.1 or later, with an OS, `NO_SYS` at 0,
  `LWIP_SOCKET`, `LWIP_TCP`, `LWIP_DNS`, `LWIP_SO_RCVTIMEO` and
  `LWIP_SO_SNDTIMEO`, and an `errno` of each task's own where more than one
  task uses sockets, as newlib's is with FreeRTOS's
  `configUSE_NEWLIB_REENTRANT`, but for lwIP 1.4 built without `ERRNO` and
  lwIP 2.0 built with `LWIP_SOCKET_SET_ERRNO` at 0, which set no `errno`: there
  the socket reads each socket's own error, with `SO_ERROR`.
- **Zephyr** (`ebisu_zephyr.h`, `ebisu_zephyr_http.h`, `ebisu_zephyr_mqtt.h`,
  in [ebisu's Zephyr module](#zephyr)): `ebisu_zephyr_system_t`, whose tasks
  are Zephyr threads of the stack size and priority it is initialized with,
  their stacks from `k_thread_stack_alloc()`, with `CONFIG_DYNAMIC_THREAD`,
  whose delays are `k_msleep()`, whose monotonic clock is `k_uptime_get()`
  and whose clock is the one the application sets with
  `ebisu_zephyr_system_set_clock()`; `ebisu_zephyr_lock_t`, a `k_mutex`;
  `ebisu_zephyr_logger()`, which writes to Zephyr's logging, as the module
  `ebisu`; and sockets over Zephyr's: `ebisu_zephyr_tcp_socket_t`, plain TCP,
  and `ebisu_zephyr_tls_socket_t`, Zephyr's TLS sockets, over its mbedTLS or
  offloaded to a modem, of the CA certificates an `ebisu_zephyr_tls_t` adds to
  Zephyr's credentials. Each looks the host up with `zsock_getaddrinfo()` and
  tries each of its addresses within its connect timeout. From Zephyr 4.2 on,
  with `CONFIG_NET_SOCKETS_TLS_CERT_VERIFY_CALLBACK`, the TLS sockets hand the
  port the server's certificate in mbedTLS's verify callback, where it checks
  the dates at an `ebisu_clock_t`'s time, as the mbedTLS port does, and pins
  and the verification the options set; without it, they check the chain and
  the name, and the dates only at the system's time, with
  `CONFIG_MBEDTLS_HAVE_TIME_DATE`. With neither a clock nor that, a
  connection that checks the certificate is refused, as the mbedTLS port
  refuses it, rather than made with the dates unchecked, unless
  `CONFIG_EBISU_ZEPHYR_TLS_OFFLOAD_CHECKS_DATES` says a modem's offloaded TLS
  checks them, for the whole build. Their `last_error` says why an operation
  failed, a certificate refused as the mbedTLS port's does, which also goes to
  the logger set, if any. `ebisu_zephyr_http_t` is an HTTP client of
  `ebisu_http_t`, Zephyr's HTTP client, and `ebisu_zephyr_mqtt_t` an MQTT
  client of `ebisu_mqtt_t`, Zephyr's MQTT library, over the port's sockets,
  with `CONFIG_MQTT_LIB_CUSTOM_TRANSPORT`, for tio's handler and updater to use
  in place of khc and kmqtt. `ebisu_zephyr_dns()` has the name servers of
  Zephyr's resolver for the DNS probe, below. The platform's socket takes the
  sockets as `EBISU_PLATFORM_TCP` `ZEPHYR` and `EBISU_PLATFORM_TLS` `ZEPHYR`.
  Needs Zephyr 3.7 or later, with `CONFIG_NET_SOCKETS`,
  `CONFIG_NET_CONTEXT_RCVTIMEO` and `CONFIG_NET_CONTEXT_SNDTIMEO`.
  On 3.7, Zephyr's TCP sends a SYN again `CONFIG_NET_TCP_RETRY_COUNT` times,
  `CONFIG_NET_TCP_INIT_RETRANSMISSION_TIMEOUT` apart, without backing off:
  about 2 seconds by default, after which a connection whose SYN-ACK was lost
  times out, whatever the connect timeout. A larger
  `CONFIG_NET_TCP_RETRY_COUNT` waits longer: up to 37 with the default 200
  ms, past which the TCP's longest timeout overflows. From 4.2 on, the SYN
  backs off.

- **mbedTLS** (`ebisu_mbedtls.h`, library `ebisu_mbedtls`):
  `ebisu_mbedtls_socket_t`, TLS 1.2 or later, 1.3 where mbedTLS has it, with
  mbedTLS 3.6 or 4.x, or mbedTLS 2 from 2.4, as vendors' SDKs ship it, with
  TLS 1.2 at the most, over another socket of the system's, of plain TCP,
  which connects, sends and receives the records, and whose timeouts are the
  connection's: the POSIX port's `ebisu_posix_tcp_socket_t`, the Win32 port's,
  or one over a microcontroller's TCP/IP stack. Its connections share an
  `ebisu_mbedtls_tls_t`: the CA certificates the server's has to chain to, PEM
  or DER, from memory, and mbedTLS's configuration, which
  `ebisu_mbedtls_tls_config()` gives the application for settings of its own,
  such as the cipher suites: the port offers those with forward secrecy and
  authenticated encryption, or, of an mbedTLS built with none, as some of
  vendors' SDKs build it, those of AES it has, with a warning in the log. It
  checks the server's certificate chain and host
  name, and each certificate's dates at an `ebisu_clock_t`'s time, in place of
  mbedTLS's own check at the system's, or at the system's time without one, as
  mbedTLS has it with `MBEDTLS_HAVE_TIME_DATE`: a device without a real-time
  clock connects with the clock alone. Built with `EBISU_TLS_RESUME`
  (`-DEBISU_TLS_RESUME=ON`), off by default, a socket that
  `ebisu_mbedtls_socket_set_session_resume()` asks to resumes the TLS 1.2
  session of its last connection to the same host and port, for an hour after
  the full handshake that checked the server's certificate. Random numbers come from PSA's
  generator, which `ebisu_mbedtls_tls_init()` starts, from mbedTLS's entropy
  sources, or with mbedTLS 2 from a CTR_DRBG of the configuration's, seeded
  from them, but for an mbedTLS 2 built without `MBEDTLS_CTR_DRBG_C` or
  `MBEDTLS_ENTROPY_C`, as some of vendors' SDKs configure it, where
  `EBISU_MBEDTLS_SETS_RNG` is 0 and the application sets the generator, a
  cryptographically secure one, with `mbedtls_ssl_conf_rng()` on
  `ebisu_mbedtls_tls_config()`: TLS's keys are made from it. A receive that
  times out leaves the connection as it was, and `recv_wait` counts what
  mbedTLS has and hasn't returned. Its `last_error` says why an operation
  failed: what the socket under it said, for what failed there, a certificate
  refused, with mbedTLS's verify flags, or another TLS failure, with mbedTLS's
  error, which also goes to the logger set with
  `ebisu_mbedtls_socket_set_logger()`, if any, unless it is built with
  `-DEBISU_LOG=OFF`. `ebisu_mbedtls_socket_get_protocol()` and
  `ebisu_mbedtls_socket_get_cipher()` give the TLS version and cipher suite a
  connection negotiated, as mbedTLS names them. Built where CMake finds
  mbedTLS: the application's, added before ebisu's, or one installed, as its
  CMake package has it, both `MbedTLS::mbedtls`, which an application with
  mbedTLS 2, which has no CMake package, names its libraries itself. Sockets
  of a configuration on more than one task at once need mbedTLS built with
  `MBEDTLS_THREADING_C`. mbedTLS 2 is past its end of life: its last release,
  2.28.10, came in March 2025, and an earlier one lacks the fixes since it.
  The port takes the one an SDK ships all the same. An application whose
  mbedTLS is built with a record smaller than the 16 KB a server may send asks
  the server for less with `mbedtls_ssl_conf_max_frag_len()`, through
  `ebisu_mbedtls_tls_config()`, which a server that doesn't take the extension
  ignores.
- **PolarSSL**, experimental (`ebisu_polarssl.h`, library `ebisu_polarssl`):
  `ebisu_polarssl_socket_t`, the mbedTLS port's socket for PolarSSL 1.3, from
  1.3.8, and mbedTLS 1.3, to its last release, 1.3.22, which kept PolarSSL's
  API: for vendors' SDKs that ship it, some with its cryptography in their
  chips' ROM. TLS 1.2, over another socket of the system's, as the mbedTLS
  port's, with the same checks of the server's certificate, the clock's dates
  among them, or the system's with `POLARSSL_HAVE_TIME`, the same
  `last_error`, logger and `recv_wait`, and the same session resumption, built
  with `EBISU_TLS_RESUME`, through `ebisu_polarssl_socket_set_session_resume()`.
  PolarSSL 1.3 has no configuration
  connections share: the `ebisu_polarssl_tls_t` keeps the CA certificates,
  the verification and a CTR_DRBG of its own, seeded from PolarSSL's entropy
  sources, and sets each connection's context from them as it connects, then
  calls the application's setup, set with `ebisu_polarssl_tls_set_setup()`,
  for settings of its own, such as the cipher suites, which the port sets as
  the mbedTLS port does, or the maximum fragment length, and the random generator, a cryptographically secure one, where
  PolarSSL is built without `POLARSSL_CTR_DRBG_C` or `POLARSSL_ENTROPY_C` and
  `EBISU_POLARSSL_SETS_RNG` is 0. Built where CMake finds PolarSSL as
  `PolarSSL::polarssl`, which an application names its library, as
  [tests/polarssl/install_polarssl.sh](https://github.com/KiiPlatform/ebisu/blob/master/tests/polarssl/install_polarssl.sh)
  writes a package that does. Sockets of a configuration on more than one task
  at once need PolarSSL built with `POLARSSL_THREADING_C`, which the port locks
  its CTR_DRBG with, as PolarSSL's has no lock of its own. Experimental: its
  API may change. PolarSSL 1.3 is past its end of life: its last release,
  1.3.22, came in February 2018, and 1.3.8, of July 2014, lacks the security
  fixes of each of the 14 since, among them that of 1.3.21 for an
  authentication bypass with optional verification, which the port, which
  requires it, doesn't take the path of. Use the mbedTLS port where mbedTLS
  2.4 or later can be had.
- **The platform's socket** (`ebisu_platform_socket.h`, library
  `ebisu_platform_socket`): sockets of plain TCP and of TLS of the ports the
  build picks, `EBISU_PLATFORM_TCP` and `EBISU_PLATFORM_TLS`, set up from
  options, for code that names no port, as
  [the platform's socket, picked at build time](#platform_socket)
  shows.

The Linux sample uses the POSIX port and the platform's sockets, of the POSIX
and OpenSSL ports there, the Windows sample the Win32 port and the same
sockets, of the Win32 and Schannel ports there, and the FreeRTOS sample the
FreeRTOS, FreeRTOS-Plus-TCP and mbedTLS ports, and the ESP32 sample the
FreeRTOS port and the platform's sockets, of the lwIP and mbedTLS ports,
through [ebisu's ESP-IDF component](#esp_idf), and the Zephyr sample the
Zephyr port, its HTTP and MQTT clients, through [ebisu's Zephyr
module](#zephyr).

On FreeRTOS, in the application's `CMakeLists.txt`, as the FreeRTOS sample's:

```cmake
# FreeRTOS-Kernel's CMake asks for these: FreeRTOSConfig.h's directory, the
# port, and a heap.
add_library(freertos_config INTERFACE)
target_include_directories(freertos_config SYSTEM INTERFACE config)
set(FREERTOS_PORT GCC_ARM_CM4F)
set(FREERTOS_HEAP 4)
add_subdirectory(FreeRTOS-Kernel)

set(BUILD_SHARED_LIBS OFF)
add_subdirectory(ebisu EXCLUDE_FROM_ALL)
target_link_libraries(firmware PRIVATE tio ebisu_freertos)
```

```c
#include <ebisu_freertos.h>
#include <tio.h>

static ebisu_freertos_system_t sys;
static ebisu_freertos_lock_t session_lock;

    /* In words of StackType_t: a task that makes TLS connections needs the
       most, for the handshake. */
    ebisu_freertos_system_init(&sys, 3072, tskIDLE_PRIORITY + 2);
    if (!ebisu_freertos_lock_init(&session_lock)) {
        /* Out of heap, without configSUPPORT_STATIC_ALLOCATION. */
    }
    tio_handler_set_system(&handler, &sys.base);
    kii_session_set_lock(&session, &session_lock.base);
```

CI runs the port's tests,
[tests/freertos](https://github.com/KiiPlatform/ebisu/blob/master/tests/freertos/README.md),
in QEMU, against the oldest kernel it supports and the latest, and on ESP-IDF's,
with two cores, in Espressif's QEMU,
[tests/esp32](https://github.com/KiiPlatform/ebisu/blob/master/tests/esp32/README.md), and the
FreeRTOS-Plus-TCP socket's,
[tests/freertos_tcp](https://github.com/KiiPlatform/ebisu/blob/master/tests/freertos_tcp/README.md),
in QEMU against servers on the host, against the oldest FreeRTOS-Plus-TCP and
kernel it supports and the latest. It runs the small tests of the libraries
too, each suite in a FreeRTOS task on the same board, with newlib:
[tests/freertos_small](https://github.com/KiiPlatform/ebisu/blob/master/tests/freertos_small/README.md),
and the large ones, against the live application, over the mbedTLS port and
the FreeRTOS-Plus-TCP socket, and over the lwIP socket, on the kernels, lwIP,
and mbedTLS 2.4.0 or PolarSSL 1.3.8, over the PolarSSL port, Realtek's SDKs
for AmebaZ and AmebaZ2 ship, configured as they configure them:
[tests/freertos_large](https://github.com/KiiPlatform/ebisu/blob/master/tests/freertos_large/README.md).

With lwIP, in the application's `CMakeLists.txt`, from lwIP 2.1 on, before
ebisu's:

```cmake
# lwIP's CMake asks for these: where it is, and its include directories:
# lwipopts.h's, and those of its port to the system, whose arch/ headers and
# sys_arch.c the application has, with the system's own headers.
set(LWIP_DIR ${CMAKE_CURRENT_SOURCE_DIR}/lwip)
set(LWIP_INCLUDE_DIRS ${LWIP_DIR}/src/include ${CMAKE_CURRENT_SOURCE_DIR}/config
    ${CMAKE_CURRENT_SOURCE_DIR}/lwip-port)
include(${LWIP_DIR}/src/Filelists.cmake)
# ebisu after: its CMake builds ebisu_lwip as lwipcore is there.
add_subdirectory(ebisu)
target_link_libraries(app PRIVATE ebisu_lwip ebisu_mbedtls tio)
```

CI runs the lwIP socket's tests,
[tests/lwip](https://github.com/KiiPlatform/ebisu/blob/master/tests/lwip/README.md),
on Linux, with lwIP in the test's own process, against lwIP 1.4.1, the oldest
the socket supports, 2.0.2, 2.1.3 and 2.2.1, the latest, each configured two
ways, and on ESP-IDF's lwIP, in Espressif's QEMU,
[tests/esp32](https://github.com/KiiPlatform/ebisu/blob/master/tests/esp32/README.md).

<a name="esp_idf"></a>
On ESP-IDF, from 5.5, ebisu's repository is an ESP-IDF component, which
[cmake/EbisuEspIdf.cmake](https://github.com/KiiPlatform/ebisu/blob/master/cmake/EbisuEspIdf.cmake)
registers: the libraries, the FreeRTOS port over ESP-IDF's FreeRTOS, the lwIP
socket and the mbedTLS port over its lwIP and mbedTLS, the platform's sockets
of those two, and the DNS probe, with `ebisu_lwip_dns()`. A project takes it
as a directory of its components named `ebisu`, as a git submodule at
`components/ebisu`, or from git with the component manager, in a component's
`idf_component.yml`:

```yaml
dependencies:
  ebisu:
    git: https://github.com/KiiPlatform/ebisu.git
    version: master
```

Taken from git so, it is a copy without git's history, whose
`ebisu_version.h` says 0.0.0, as
[version/EbisuVersion.cmake](https://github.com/KiiPlatform/ebisu/blob/master/version/EbisuVersion.cmake)
has a copy without it: a submodule has the history. `idf.py menuconfig` has
its options under "ebisu", those of its CMake build.
ESP-IDF's FreeRTOS counts a task's stack in bytes. Sockets of one TLS
configuration on more than one task need `CONFIG_MBEDTLS_THREADING_C`, with
`CONFIG_MBEDTLS_THREADING_PTHREAD`, and ESP-IDF 5's
`CONFIG_MBEDTLS_THREADING_ALT` off. ESP-IDF's bundle of CA certificates checks
certificates in mbedTLS's verify callback, which the mbedTLS port takes for
their dates, so the CA certificates are the application's: the [ESP32
sample](https://github.com/KiiPlatform/ebisu/blob/master/tio/esp32-sample/README.md)
embeds them. CI builds that sample with ESP-IDF 5.5 and 6.1, and runs it in
Espressif's QEMU with each.

<a name="zephyr"></a>
On Zephyr, from 3.7, ebisu's repository is a Zephyr module,
[zephyr/module.yml](https://github.com/KiiPlatform/ebisu/blob/master/zephyr/module.yml):
the libraries, the Zephyr port, and the DNS probe, with `ebisu_zephyr_dns()`,
built into a Zephyr library with `CONFIG_EBISU`, which needs
`CONFIG_NETWORKING` and `CONFIG_NET_SOCKETS`. A west manifest takes it as a
project, or an application's `CMakeLists.txt` adds its directory to
`ZEPHYR_EXTRA_MODULES` before `find_package(Zephyr)`, as the [Zephyr
sample](https://github.com/KiiPlatform/ebisu/blob/master/tio/zephyr-sample/README.md)
does. Its options are under "ebisu" in `west build -t menuconfig`:
`CONFIG_EBISU_ZEPHYR_HTTP` and `CONFIG_EBISU_ZEPHYR_MQTT`, with Zephyr's HTTP
client and MQTT library, `CONFIG_EBISU_KHC` and `CONFIG_EBISU_KMQTT` for
ebisu's own, the platform's socket's TLS, Zephyr's TLS sockets, the mbedTLS
port over Zephyr's mbedTLS, or none, and its log level. Its threads need
`CONFIG_DYNAMIC_THREAD` and `CONFIG_DYNAMIC_THREAD_ALLOC`, and a heap for
them. The sample's Kconfig.tls sets Zephyr's mbedTLS up as Kii Cloud's
servers need it, under the options' names in mbedTLS 3.6, Zephyr's up to 4.3,
and in mbedTLS 4, from 4.4 on. CI builds that sample with Zephyr 3.7, 4.2, 4.3
and 4.5, and runs it in QEMU with each,
and `ebisu_zephyr_mqtt_t` against the broker tests' Mosquitto broker with
each, over TLS and plain TCP, in QEMU too: see
[tests/zephyr_broker_test](https://github.com/KiiPlatform/ebisu/blob/master/tests/zephyr_broker_test/run.sh).

With mbedTLS over the POSIX port's socket, and the CA certificates of the
application's:

```c
#include <ebisu_mbedtls.h>
#include <ebisu_posix.h>
#include <khc.h>

static ebisu_mbedtls_tls_t tls;
static ebisu_posix_tcp_socket_t tcp;
static ebisu_mbedtls_socket_t sock;
static khc_t http;

    /* ca_pem with its NUL, and its size counting it. */
    int ret = 0;
    if (!ebisu_mbedtls_tls_init(&tls, (const unsigned char*)ca_pem, ca_pem_size, &ret)) {
        /* mbedTLS's or PSA's error. */
    }
    ebisu_posix_tcp_socket_init(&tcp, 15, 15);
    ebisu_mbedtls_socket_init(&sock, &tcp.base, &tls);
    /* The system's time. A device without a real-time clock has an
       ebisu_server_clock_t's instead. */
    ebisu_mbedtls_socket_set_clock(&sock, ebisu_system_clock(ebisu_posix_system()));
    /* The handshake in 30 seconds, whatever the server does. */
    ebisu_mbedtls_socket_set_handshake_timeout(&sock, ebisu_posix_system(), 30);
    /* khc sends the handler's requests on it. */
    khc_init(&http);
    khc_set_socket(&http, &sock.base);
    tio_handler_set_http(&handler, &http.base);
```

The socket under the TLS one bounds each wait for the server with its receive
timeout, and not how many of them a handshake takes: a server that takes the
connection and then says nothing to a socket with no receive timeout, or sends
a byte at a time, would keep `connect` from returning.
`ebisu_mbedtls_socket_set_handshake_timeout()`, and
`ebisu_polarssl_socket_set_handshake_timeout()`, bound the handshake as a
whole, by the system's `monotonic_ms`. The OpenSSL and Schannel sockets, which
connect themselves, bound theirs by their connect timeout.


<a name="socket_on_its_own"></a>
## A socket on its own

Each port's socket is an `ebisu_socket_t`, as core's `ebisu_socket.h`
describes, whose operations khc and kmqtt call, and so can an application, for
a protocol of its own over TCP, plain or over TLS. It connects to a host and
port, sends and receives as the protocol has it, and closes: the same socket,
set up the same way, its CA, timeouts and logger included. `send` may send
less than it is given, and `recv` returns what has come, 0 bytes once the
server has closed the connection. After `EBISU_SOCK_FAIL`, `last_error` says
why.

```c
#include <ebisu_openssl.h>

    ebisu_openssl_socket_t sock;
    ebisu_openssl_socket_init(&sock, 10, 10);
    ebisu_socket_t* s = &sock.base;

    if (s->ops->connect(s, "device.example.com", 8443) != EBISU_SOCK_OK) {
        long detail = 0;
        ebisu_sock_error_t why = s->ops->last_error(s, &detail);
        /* ... */
    }
    for (size_t at = 0, sent = 0; at < length; at += sent) {
        if (s->ops->send(s, data + at, length - at, &sent) != EBISU_SOCK_OK) {
            /* ... */
        }
    }
    char reply[256];
    size_t received = 0;
    if (s->ops->recv(s, reply, sizeof(reply), &received) == EBISU_SOCK_OK &&
            received == 0) {
        /* The server closed the connection. */
    }
    s->ops->close(s);
```

The ports don't depend on khc or kmqtt. Built with `-DEBISU_KHC=OFF` and
`-DEBISU_KMQTT=OFF`, for an application that gives kii and tio clients over
libcurl, libmosquitto or WinHTTP, which connect by themselves, the sockets are
built and installed as before, for the application's own connections.

## An HTTP client over libcurl

On a system with libcurl 7.54.0 or later, `ebisu_curl` (`ebisu_curl.h`) is an
`ebisu_http_t`, as core's `ebisu_http.h` describes, which kii and tio take in
place of khc: `ebisu_curl_http_t` performs each request on an easy handle of
the application's. What the application sets on the handle stays, such as
the CA to verify servers against, a proxy or the TLS versions it allows, and
so does the connection, for the next request to the same server. Each request
sets its URL, method, headers and body, the callbacks that take the response,
and its timeout, and has libcurl follow no redirect, as the body is given only
once. The application calls `curl_global_init()` first, as libcurl asks, and
keeps the handle for the client alone while it is in use.

```c
#include <ebisu_curl.h>
#include <kii.h>

    curl_global_init(CURL_GLOBAL_DEFAULT);
    CURL* curl = curl_easy_init();
    curl_easy_setopt(curl, CURLOPT_CAINFO, "/etc/ssl/certs/ca-certificates.crt");

    ebisu_curl_http_t http;
    ebisu_curl_http_init(&http, curl);
    kii_set_http(&kii, &http.base);
```

The request's timeout bounds looking the host up only with a libcurl that
resolves names itself, with its threaded resolver or c-ares, as `curl -V`'s
`AsynchDNS` says: the client asks for no signals, `CURLOPT_NOSIGNAL`, which
the application's other threads would get. With the system's resolver alone,
a lookup takes as long as the C library's does, and the request's timeout,
which counts from its start, ends the request only once the lookup has
returned.

It is built where CMake finds libcurl. Built with `-DEBISU_KHC=OFF`, ebisu
leaves khc out, which the application then doesn't link.

## An MQTT client over libmosquitto

On a system with libmosquitto 1.6 or later, `ebisu_mosquitto`
(`ebisu_mosquitto.h`) is an `ebisu_mqtt_t`, as core's `ebisu_mqtt.h`
describes, which kii's push task and tio's handler take in place of kmqtt.
libmosquitto fixes a client's identifier and clean session when it makes it,
so `ebisu_mosquitto_mqtt_t` makes a libmosquitto client for each connection,
from what the task connects with: over TLS, with the CA certificates set by
`ebisu_mosquitto_mqtt_set_ca()`, without which it doesn't connect over TLS,
and set up besides by the callback set by
`ebisu_mosquitto_mqtt_set_cb_set_up()`. libmosquitto sends PINGREQ as the
keep-alive asks, at least 5 seconds, and the client waits for its connection
and CONNACK, and for SUBACK, as long as `ebisu_mosquitto_mqtt_set_timeout()`
says, 30 seconds unless set. That bounds all of a connect but looking the host
up, which libmosquitto does as long as the C library does. The application calls `mosquitto_lib_init()` first, as libmosquitto
asks, and `ebisu_mosquitto_mqtt_destroy()` once done with it.

```c
#include <ebisu_mosquitto.h>
#include <kii.h>

    mosquitto_lib_init();
    ebisu_mosquitto_mqtt_t mqtt;
    ebisu_mosquitto_mqtt_init(&mqtt);
    ebisu_mosquitto_mqtt_set_ca(&mqtt, "/etc/ssl/certs/ca-certificates.crt", NULL);
    kii_set_mqtt(&kii, &mqtt.base);
```

Unlike kmqtt, libmosquitto acknowledges a message received at QoS 1 before it
hands it over, so one lost while the push callback has it isn't sent again; a
message given to `kii_mqtt_publish()` is sent again, after a connection lost,
with an identifier of libmosquitto's, not the one it had. It is built where
CMake finds libmosquitto's header and library, or where
`EBISU_MOSQUITTO_INCLUDE_DIR` and `EBISU_MOSQUITTO_LIBRARY` say. Built with
`-DEBISU_KMQTT=OFF`, ebisu leaves kmqtt out, which the application then
doesn't link.

## An HTTP client over WinHTTP

On Windows, `ebisu_winhttp` (`ebisu_winhttp.h`) is an `ebisu_http_t` over
WinHTTP, Windows' own HTTP client, which kii and tio take in place of khc:
`ebisu_winhttp_http_t` performs each request in a WinHTTP session of the
application's, opened without `WINHTTP_FLAG_ASYNC`. What the application sets
on the session stays, such as the proxy, the user agent and the TLS versions
it allows, and so do its connections, for the next request to the same
server. WinHTTP verifies servers against Windows' certificate store. Each
request sets its method, path, headers and body, follows no redirect, as the
body is given only once, and keeps no cookie and answers no challenge to
authenticate. The session's timeouts bound each step of a request, cut to
what is left of the request's own. WinHTTP checks them every few seconds, every
4 on Windows Server 2025, so a request a server doesn't answer ends at the
first check after its timeout: one of 300 ms after 4 seconds. The client takes
no asynchronous session, which would let it end a request at its timeout:
where a request has to end then, khc over the Schannel socket ends it within
a tenth of a second of its timeout while it waits for the server.

```c
#include <ebisu_winhttp.h>
#include <kii.h>

    HINTERNET session = WinHttpOpen(L"my-thing/1.0",
            WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
            WINHTTP_NO_PROXY_BYPASS, 0);

    ebisu_winhttp_http_t http;
    ebisu_winhttp_http_init(&http, session);
    kii_set_http(&kii, &http.base);
```

WinHTTP takes a request as UTF-16 and doesn't say how it writes it, and sends a
backslash in the path as a slash, so the client sends only a method, host,
path and headers of ASCII, with no backslash in the path, and fails any other
request before anything is sent. A response's headers come in WinHTTP's order
and converted from the system's code page, and an interim response's status
reaches `on_response`, but none of its headers. A connection closed before the
final response fails the request as a response that isn't one would, as
WinHTTP can't tell the two apart. `WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY`
needs Windows 8.1 or later, and a body sent chunked, of a length unknown,
Windows Vista. With khc left out, `-DEBISU_KHC=OFF`, and the push task given
kmqtt over the Schannel socket, an application on Windows needs no HTTP
client of ebisu's own.

## Hosts given as addresses

A certificate names the IP addresses it's issued for separately from its DNS
names. The TLS sockets check a host given as an IPv4 or IPv6 address against
those addresses, and a host name against the names. A certificate that has the
address's text as a name doesn't pass. The mbedTLS, PolarSSL and Schannel
sockets make the check themselves, so it's the same with every version of the
libraries and of Windows. For an address, the server is sent no server name,
which TLS allows for names only.


## Servers whose certificates no CA issued

The TLS ports check the server's certificate in full: a chain to a CA
certificate trusted, in date, issued for the host connected to. A server on a
local network often has a certificate it made itself, or one of a private CA
that doesn't name the address it's reached at. For those, a configuration can
check less, as `ebisu_tls_verify_t` in `ebisu_socket.h` has it, with
`ebisu_openssl_tls_set_verify()`, `ebisu_mbedtls_tls_set_verify()` and, on a
socket, `ebisu_schannel_socket_set_verify()`:

- **`EBISU_TLS_VERIFY_CHAIN`:** the chain and the dates, not the name.
- **`EBISU_TLS_VERIFY_PIN`:** the SHA-256 of the certificate, or of its public
  key, known beforehand; nothing else. A pin of the public key stays the same
  when the server makes a new certificate for the same key.
- **`EBISU_TLS_VERIFY_NONE`:** nothing. The connection is encrypted, but
  whoever answers for the address is taken for the server, and each connection
  logs a warning that it wasn't verified.

Each is asked for; none is a default, and the configuration that sockets
without one share is always checked in full. A pin is computed from the
server's certificate with the `openssl` command:

```sh
# Of the certificate:
openssl x509 -in server.pem -outform der | openssl dgst -sha256
# Of its public key:
openssl x509 -in server.pem -pubkey -noout | openssl pkey -pubin -outform der | openssl dgst -sha256
```

```c
#include <ebisu_openssl.h>

static ebisu_openssl_tls_t tls;
static ebisu_openssl_socket_t sock;

    /* The server's public key's SHA-256, as the second command prints it. */
    static const unsigned char pin[EBISU_TLS_PIN_SIZE] = { 0x5c, 0x1f, /* ... */ };
    if (!ebisu_openssl_tls_init(&tls, NULL, NULL, NULL) ||
            !ebisu_openssl_tls_set_verify(&tls, EBISU_TLS_VERIFY_PIN, pin)) {
        /* OpenSSL failed, or memory ran out. */
    }
    ebisu_openssl_socket_init(&sock, 15, 15);
    ebisu_openssl_socket_set_tls(&sock, &tls);
```

With mbedTLS, a configuration that pins or checks nothing needs no CA
certificates: `ebisu_mbedtls_tls_init(&tls, NULL, 0)`.

## Connections held for long

A connection held open for hours, with a small request now and then, meets
two things TCP does by default. A peer that went away, by losing power or
through a NAT on the way dropping the idle connection's entry, is noticed only
when the next request goes unanswered. And Nagle's algorithm holds a small
segment back while an earlier one is unacknowledged, so a request written in
two pieces can wait for the first's ACK.

Each TCP socket of the ports can ask for keepalive and for `TCP_NODELAY`,
neither of which it has unless asked. Both apply from the next connect:

| Socket | Keepalive | `TCP_NODELAY` |
|---|---|---|
| `ebisu_posix_tcp_socket_t` | `ebisu_posix_tcp_socket_set_keepalive()` | `ebisu_posix_tcp_socket_set_nodelay()` |
| `ebisu_openssl_socket_t` | `ebisu_openssl_socket_set_keepalive()` | `ebisu_openssl_socket_set_nodelay()` |
| `ebisu_win32_tcp_socket_t` | `ebisu_win32_tcp_socket_set_keepalive()` | `ebisu_win32_tcp_socket_set_nodelay()` |
| `ebisu_schannel_socket_t` | `ebisu_schannel_socket_set_keepalive()` | `ebisu_schannel_socket_set_nodelay()` |
| `ebisu_lwip_tcp_socket_t` | `ebisu_lwip_tcp_socket_set_keepalive()` | `ebisu_lwip_tcp_socket_set_nodelay()` |

Keepalive takes the seconds idle before the first probe, the seconds between
probes and the count of probes unanswered before the connection is given up,
0 leaving the last two to the system: `SO_KEEPALIVE`, with `TCP_KEEPIDLE`
(`TCP_KEEPALIVE` on macOS), `TCP_KEEPINTVL` and `TCP_KEEPCNT`. Windows takes
them from Windows 10, version 1709. A peer that has gone is noticed within
about idle + interval × count seconds of the connection going idle: a send or
a receive then fails. An option the system can't set, or a value it refuses, is
said at `EBISU_LOG_WARNING` to the socket's logger, and the connection made
without it. lwIP takes the idle time, interval and count with
`LWIP_TCP_KEEPALIVE`; without it, it probes after its defaults, 2 hours, then
every 75 seconds, 9 times, which the socket says.

```c
    ebisu_openssl_socket_init(&sock, 15, 15);
    /* Probes after a minute idle, 10 s apart: a peer gone is noticed within
       about 1.5 minutes. */
    ebisu_openssl_socket_set_keepalive(&sock, 60, 10, 3);
    ebisu_openssl_socket_set_nodelay(&sock, true);
```

The mbedTLS port's socket goes over another, whose options these are.
FreeRTOS-Plus-TCP has neither per socket. It sends keepalive probes on every
connection when `FreeRTOSIPConfig.h` sets `ipconfigTCP_KEEP_ALIVE` to 1, with
`ipconfigTCP_KEEP_ALIVE_INTERVAL` seconds between them. With its sliding
windows, `ipconfigUSE_TCP_WIN` at 1 as by default, it has no Nagle's algorithm:
a small segment goes as soon as the peer's window has room, unless a socket
asks for full-size ones with `FREERTOS_SO_SET_FULL_SIZE`, which
`ebisu_freertos_tcp_socket_t` doesn't. Without them, one segment is
unacknowledged at a time, so a request in two pieces waits for the first's ACK
all the same.

## Setting sockets up from options

Each socket of plain TCP also takes all of its settings at once, from core's
`ebisu_socket_options_t`, which is the same for every port's: the receive,
send and connect timeouts, keepalive, `TCP_NODELAY`, the logger, and a setup
callback. Code that sets its sockets up so names one call of the port's, and
none of its setters:

```c
    ebisu_socket_options_t options;
    ebisu_socket_options_init(&options);
    options.to_recv = 15;
    options.to_send = 15;
    options.keepalive_idle = 60;
    options.keepalive_interval = 10;
    options.keepalive_count = 3;
    options.nodelay = true;
    options.logger = logger;
    if (!ebisu_posix_tcp_socket_init_options(&sock, &options)) {
        /* The logger says which option the port can't set. */
    }
```

A field left 0 asks for nothing, and the socket has the port's default for it,
as without its setter: `to_connect` 0 is `to_send`'s, as it is for the ports'
init calls. What a port can't do, it refuses, rather than connect without it,
and its logger names the field:

| Socket | Init call | Refuses |
|---|---|---|
| `ebisu_posix_tcp_socket_t` | `ebisu_posix_tcp_socket_init_options()` | keepalive's times, where the system has no way to set them; Linux, macOS and FreeBSD have |
| `ebisu_win32_tcp_socket_t` | `ebisu_win32_tcp_socket_init_options()` | keepalive's times, where the headers have no way to set them; MinGW-w64's and the Windows SDK's have |
| `ebisu_lwip_tcp_socket_t` | `ebisu_lwip_tcp_socket_init_options()` | `keepalive_idle`, without `LWIP_TCP_KEEPALIVE` |
| `ebisu_freertos_tcp_socket_t` | `ebisu_freertos_tcp_socket_init_options()` | `keepalive_idle`, which is `FreeRTOSIPConfig.h`'s; `nodelay` without `ipconfigUSE_TCP_WIN` |

The setup callback is for what the options don't have. It is called with the
port's own socket, made and not yet connected, for each address the port tries,
`EBISU_SOCKET_STAGE_TCP`, and with the address, whose family says which of
IPv4's and IPv6's options apply: for binding to an interface or a source
address, a mark, a type of service. The application's code for that port casts
the socket:

| Socket | `native` points to |
|---|---|
| `ebisu_posix_tcp_socket_t` | the file descriptor, an `int` |
| `ebisu_win32_tcp_socket_t` | the `SOCKET` |
| `ebisu_lwip_tcp_socket_t` | lwIP's socket, an `int` |
| `ebisu_freertos_tcp_socket_t` | the `Socket_t` |

```c
static bool bind_to_eth1(const ebisu_socket_setup_info_t* info, void* userdata)
{
    const int fd = *(const int*)info->native;
    return setsockopt(fd, SOL_SOCKET, SO_BINDTODEVICE, "eth1", 5) == 0;
}
```

A callback that returns false fails the connect, with
`EBISU_SOCK_ERROR_SETUP`, and the host's other addresses aren't tried. The
ports set their own options once connected, over any of the same the callback
set. Each socket has a setter for it too, such as
`ebisu_posix_tcp_socket_set_setup()`.

### TLS from options

A TLS port's configuration, which its sockets share, takes core's
`ebisu_tls_options_t` likewise: how the server's certificate is checked, and
its pin; the CA certificates, in memory, PEM or DER, or in a file, or the
system's without either; whether connections resume sessions, and for how
long; the clock; how long the handshake may take; and the system that times
the handshake and the sessions, for the ports that time them themselves. Its
sockets are then set up from it and from their own `ebisu_socket_options_t`:

```c
    ebisu_tls_options_t tls_options;
    ebisu_tls_options_init(&tls_options);
    tls_options.ca_file = "/etc/ssl/certs/ca-certificates.crt";
    tls_options.resumption = EBISU_TLS_RESUMPTION_ON;
    tls_options.session_lifetime = 600;
    tls_options.logger = logger;
    ebisu_openssl_tls_t tls;
    if (!ebisu_openssl_tls_init_options(&tls, &tls_options, NULL)) {
        /* The logger says which option the port can't take. */
    }
    ebisu_openssl_socket_t http;
    ebisu_openssl_socket_init_options(&http, &tls, &options);
```

mbedTLS's and PolarSSL's sockets go over another, which is set up from the
same socket options, and theirs takes the configuration and the socket under
it: `ebisu_mbedtls_socket_init_options(&sock, &tcp.base, &tls, &options)`.
Schannel has no configuration of its own, its credentials and root store being
the system's, and `ebisu_schannel_tls_t` holds what its sockets are set up
with all the same. What each refuses:

| Configuration | Refuses |
|---|---|
| `ebisu_openssl_tls_init_options()` | `ca` with `ca_file`; `EBISU_TLS_VERIFY_PIN` without a pin |
| `ebisu_mbedtls_tls_init_options()`, `ebisu_polarssl_tls_init_options()` | `ca` with `ca_file`; `ca_file` without the library's `FS_IO`; neither, to check a chain, as the library has no system's CA certificates; `EBISU_TLS_RESUMPTION_ON` without `EBISU_TLS_RESUME`; it and `to_handshake` without a `system` |
| `ebisu_schannel_tls_init_options()` | `ca` and `ca_file`, as it checks against the Windows root store; `resumption` but the default, as the session cache is Windows'; `EBISU_TLS_VERIFY_PIN` without a pin |

`to_handshake` left 0 is the port's default: the connect timeout's for
OpenSSL and Schannel, which have a setter for one of its own,
`ebisu_openssl_socket_set_handshake_timeout()` and
`ebisu_schannel_socket_set_handshake_timeout()`, and for mbedTLS and PolarSSL
none but each wait's.

The setup callback is called at `EBISU_SOCKET_STAGE_TLS` too, once the TCP
connection is made and before the handshake, with the TLS library's object for
the connection, which the port has set up already, for what the configuration
doesn't have, such as ALPN, the cipher suites or the lowest version:

| Socket | `native` at `EBISU_SOCKET_STAGE_TLS` |
|---|---|
| `ebisu_openssl_socket_t` | the `SSL*` |
| `ebisu_mbedtls_socket_t` | the `mbedtls_ssl_context*` |
| `ebisu_polarssl_socket_t` | the `ssl_context*` |
| `ebisu_schannel_socket_t` | the `CredHandle*` the handshake is made with, which the callback may point at credentials of its own |

What every connection of an OpenSSL configuration shares is set on its
`SSL_CTX`, which `ebisu_openssl_tls_ssl_ctx()` gives, as
`ebisu_mbedtls_tls_config()` gives mbedTLS's.

<a name="platform_socket"></a>
### The platform's socket, picked at build time

`ebisu_platform_socket.h`, library `ebisu_platform_socket`, has sockets of
the TCP port and the TLS port the build picks, set up from the options, for
code that names no port at all. CMake picks them, `EBISU_PLATFORM_TCP`,
`posix`, `win32`, `lwip` or `freertos_tcp`, and `EBISU_PLATFORM_TLS`,
`openssl`, `schannel`, `mbedtls`, `polarssl` or `none`, each a port the build
has. Left empty, the TCP port is the one built, if only one is, and the TLS
port Schannel on Windows, or else the first built of OpenSSL, mbedTLS and
PolarSSL; with more than one TCP port and none picked, there is no library,
and the configure says so.

```c
    ebisu_platform_tls_t tls;
    if (!ebisu_platform_tls_init(&tls, &tls_options, NULL)) {
        /* The logger says which option the port can't take. */
    }
    ebisu_platform_tls_socket_t http, mqtt;
    ebisu_socket_t* http_socket = ebisu_platform_tls_socket_init(&http, &tls, &options);
    ebisu_socket_t* mqtt_socket = ebisu_platform_tls_socket_init(&mqtt, &tls, &options);
```

`ebisu_platform_tcp_socket_t`, `ebisu_platform_tls_t` and
`ebisu_platform_tls_socket_t` are the ports' types, or hold them, in storage
of the caller's: the TLS socket's `tls` is the TLS port's socket, for its own
calls, and over mbedTLS and PolarSSL its `tcp` is the socket under it, set up
from the same options, which calls the setup at `EBISU_SOCKET_STAGE_TCP`. Each
init call returns the socket for ebisu, or `NULL` if a port refused an option.
`ebisu_platform_tls_socket_get_protocol()` and `_get_cipher()` say what the
connection negotiated. `ebisu_platform_tls_library_compiled()` and
`_running()` name the TLS library and its version, as its headers say it and
as the library says it at run time, which differ where it is a shared object
the system has updated: for an application's `--version`, without naming the
library. What the ports take of the options, macros say, for
code that asks only what they take:

| Macro | 1 where |
|---|---|
| `EBISU_PLATFORM_TCP_KEEPALIVE` | the TCP port sets keepalive's times: but on FreeRTOS-Plus-TCP, lwIP without `LWIP_TCP_KEEPALIVE`, and a system without `TCP_KEEPIDLE` |
| `EBISU_PLATFORM_TLS_CA_SYSTEM` | the TLS port has the system's CA certificates: OpenSSL's and Schannel's |
| `EBISU_PLATFORM_TLS_CA_MEMORY` | it takes them in memory: all but Schannel's |
| `EBISU_PLATFORM_TLS_CA_FILE` | it takes a file of them: OpenSSL's, and mbedTLS's and PolarSSL's with their `FS_IO` |
| `EBISU_PLATFORM_TLS_RESUMPTION` | it takes `resumption` other than the default: OpenSSL's, and mbedTLS's and PolarSSL's with `EBISU_TLS_RESUME` |

With lwIP, the macros read lwIP's options, from its headers, which the build
gives the library's users as lwIP's own targets take them. The large tests and
the broker tests go through these sockets.

## Loggers

`ebisu_loggers.h`, library `ebisu_loggers`, built on POSIX and on Windows, has
loggers that take a port's diagnostics, or an application's own messages
through core's `ebisu_log()`. Each has a level, the least important it writes,
and drops what matters less, so a port can be given one at `EBISU_LOG_DEBUG`
and another at `EBISU_LOG_ERROR` together, through core's `ebisu_log_fanout_t`.
Each may be called from more than one task at once, and cuts a message longer
than `EBISU_LOGGER_LINE_MAX`, 1024 bytes, short with `...`.

Nothing in ebisu logs until it is given a logger, the ports included, and
`ebisu_log()` drops a message given none. To see a port's failures on stderr,
give it an `ebisu_stdio_logger_t` on `stderr` at `EBISU_LOG_WARNING`.

- **To a stdio stream** (`ebisu_stdio_logger_t`): a line of the level and the
  message, as in `error: failed to connect to example.com.`, to `stderr` or a
  file, written with one call and flushed.
- **To a file kept under a size** (`ebisu_file_logger_t`): the same lines, to a
  file at a path. When a line would take it past its size, the file is renamed
  to its path with `.1` after it, which replaces the one there, and a new one
  started, so that a device's flash holds at most twice the size, and the last
  of the log. The line is formatted before the lock it is given is taken, and
  written, counted and the file renamed under it. With
  `ebisu_file_logger_set_timestamps()`, each line starts with the system's time
  of day, in UTC to the millisecond, as RFC 3339 has it, as in
  `2026-11-15T07:46:05.123Z error: failed to connect to example.com.`, taken
  under the lock, so that a file's times are in the order of its lines.
- **To syslog** (`ebisu_syslog_logger_t`, on POSIX): `syslog()`, with a
  facility and the severity of the level. `openlog()` is the application's to
  call, if it wants to.
- **To a syslog server over UDP** (`ebisu_syslog_udp_logger_t`): a datagram for
  each message, formatted as RFC 5424 says, with the time to the millisecond,
  the host's name, the application's and the process's identifier, and sent as
  RFC 5426 does, to an IPv4 or IPv6 server looked up once, when the logger is
  initialized. The host's name can be another than the system's, such as a
  device's serial number, for a server to tell devices apart that all have
  the same. Sending never waits: what the socket can't take at once is
  dropped, as is what the network loses.

```c
#include <ebisu_loggers.h>
#include <ebisu_openssl.h>
#include <syslog.h>

static ebisu_stdio_logger_t to_stderr;
static ebisu_syslog_logger_t to_syslog;
static ebisu_syslog_udp_logger_t to_server;
static ebisu_logger_t* loggers[] = { &to_stderr.base, &to_syslog.base, &to_server.base };
static ebisu_log_fanout_t logger;

    ebisu_stdio_logger_init(&to_stderr, stderr, EBISU_LOG_WARNING);
    ebisu_syslog_logger_init(&to_syslog, LOG_DAEMON, EBISU_LOG_INFO);
    /* NULL for the host's name, as gethostname() gives it. A server that can't
       be looked up leaves a logger that drops everything. */
    ebisu_syslog_udp_logger_init(&to_server, "logs.example.com", 514, NULL, "my-device", 3,
            EBISU_LOG_DEBUG, NULL);
    ebisu_log_fanout_init(&logger, loggers, 3);

    ebisu_openssl_socket_set_logger(&sock, &logger.base);
    ebisu_log(&logger.base, EBISU_LOG_INFO, "started, version %s", "1.0");
    ...
    ebisu_syslog_udp_logger_close(&to_server);
```

The loggers' levels and the fan-out's array are set before they are used, and
don't change. Core's `ebisu_log_level_filter_t` wraps any logger in a level that
can change while it logs, as from a server's configuration, which
`ebisu_log_level_parse()` reads the name of. Core's `ebisu_log_slot_t` is a place
in the array for a logger that can be put in, changed or taken out while tasks
log through it: a logger to a syslog server, changed for one to another server,
or with another host name, by initializing the new one, putting it in, and
closing the old one, which no message is going to once the change returns; or
taken out while the application doesn't want its logs sent.

```c
static ebisu_posix_lock_t lock;
static ebisu_log_slot_t remote;
static ebisu_log_level_filter_t filtered;
static ebisu_logger_t* loggers[] = { &to_stderr.base, &remote.base };
static ebisu_log_fanout_t all;
static ebisu_syslog_udp_logger_t servers[2];

    ebisu_posix_lock_init(&lock);
    ebisu_log_slot_init(&remote, &lock.base);
    ebisu_log_fanout_init(&all, loggers, 2);
    ebisu_log_level_filter_init(&filtered, &all.base, EBISU_LOG_INFO, &lock.base);

    /* Later, from any task. */
    ebisu_log_level_filter_set_level(&filtered, EBISU_LOG_DEBUG);
    ebisu_syslog_udp_logger_init(&servers[1], "logs.example.com", 514, host_name, "my-device",
            3, EBISU_LOG_DEBUG, NULL);
    ebisu_logger_t* old = ebisu_log_slot_set(&remote, &servers[1].base);
    if (old != NULL) {
        ebisu_syslog_udp_logger_close(&servers[0]);
    }
```

## DNS probe

`ebisu_dns_probe.h`, library `ebisu_dns_probe`, asks whether the name servers
answer before a host is looked up. `getaddrinfo()` can't be given a timeout:
when the servers don't answer, a lookup waits for as long as the C library
keeps asking them again, and so does the task that looked up: how long is
below.

The probe needs nothing of the system's itself: it asks the name servers an
`ebisu_dns_t` of core's lists, as that has them asked. The POSIX, Win32,
FreeRTOS-Plus-TCP and lwIP ports have the system's:

- `ebisu_posix_dns()`: the servers of `/etc/resolv.conf`, as the C libraries
  read it, or 127.0.0.1 without one, asked over BSD sockets;
- `ebisu_win32_dns()`: those of the network adapters that are up, as
  `GetAdaptersAddresses()` lists them, but the placeholders `fec0:0:0:ffff::1`
  to `::3`, which Windows lists for an adapter without an IPv6 server, asked
  over Winsock. Without any, none is.
- `ebisu_freertos_tcp_dns()`: those FreeRTOS-Plus-TCP's DNS client asks, in
  the order it asks them: of the family it prefers, those of the first
  end-point that has one, from the one the next lookup asks, as DHCP, RA or the
  application set them, asked over a UDP socket of FreeRTOS-Plus-TCP's. ICMP's
  port unreachable doesn't reach that socket, so a server nothing listens on
  doesn't answer in time, rather than refuse.
- `ebisu_lwip_dns()`: those lwIP's DNS client asks, in the order it asks them:
  the first of `dns_getserver()`'s, and each next while it is set, as DHCP, RA
  or `dns_setserver()` set them, asked over a UDP socket of lwIP's. lwIP tells
  that socket nothing of ICMP's port unreachable, so a server nothing listens
  on doesn't answer in time, rather than refuse.

An application on another system implements the two operations that matter,
`servers` and `ask`, and the probe works there too.

`ebisu_dns_probe()` sends one query for the host to each of the first 3
servers in turn, until one answers, giving each the time it is given.
`ebisu_dns_probe_servers()` asks the servers it is given instead. Any answer
counts, that the name doesn't exist too: the probe tells only whether a server
answers. A host that needs no server, an address or localhost, needs no probe.

`ebisu_dns_probe_wait()` probes until a server answers, every so often and
for so long at most, by the system's `monotonic_ms` and `delay_ms`: for a
program started before its network is up, which would otherwise fail its
first lookup. It returns what the last probe found.

`ebisu_dns_probe_socket_t` probes before another socket connects, and fails the
connect if no server answers, with `EBISU_SOCK_ERROR_DNS`, rather than have
the other socket look the host up. The rest is the other socket's, which may be
any: the OpenSSL, Schannel or mbedTLS port's, or the POSIX, Win32,
FreeRTOS-Plus-TCP or lwIP port's of plain TCP.

```c
#include <ebisu_dns_probe.h>
#include <ebisu_openssl.h>
#include <ebisu_posix.h>
#include <khc.h>

static ebisu_openssl_socket_t tls;
static ebisu_dns_probe_socket_t sock;
/* What kii sends its requests through. */
static khc_t http;

    ebisu_openssl_socket_init(&tls, 30, 30);
    /* Each server has 3 seconds to answer. */
    ebisu_dns_probe_socket_init(&sock, &tls.base, ebisu_posix_dns(), 3000);
    ebisu_dns_probe_socket_set_logger(&sock, &logger.base);
    khc_set_socket(&http, &sock.base);
```

`ebisu_syslog_udp_logger_init()` looks its server up too, once: probing the
server's name first tells whether that lookup would wait.

The probe is for a device whose lookups all go to the name servers. A name
that `/etc/hosts` or another source has still needs a server to answer the
probe.

### How long a lookup waits

When the name servers don't answer, a lookup ends when the C library gives up
on them. The UDP logger's init waits that long, and the thread for a host and
port of the OpenSSL port, or of the POSIX port's plain socket, lasts that long. Timed with servers that never answer, and
`/etc/resolv.conf`'s default options:

| Servers                     | glibc 2.26, 2.39 | musl 1.1.24, 1.2.5 |
|-----------------------------|------------------|--------------------|
| 1                           | 10 s             | 5 s                |
| 3                           | 28 s             | 5 s                |
| 3, and 2 `search` domains   | 56 s             | 5 s                |

glibc asks the servers one after the other, and a search list makes it ask
them again. musl asks them all at once, and gives up after its timeout.

`options timeout:1 attempts:1` in `/etc/resolv.conf` makes the wait 1 second
for one server, with either library, for every program on the system. glibc
also reads options from the environment variable `RES_OPTIONS`, for one
program: `RES_OPTIONS="timeout:1 attempts:1"` makes three servers' wait 3
seconds. musl doesn't read it, and glibc ignores it for a program that runs
with more than its user's privileges: setuid, setgid, or given file
capabilities, such as `cap_net_bind_service`. A shorter timeout fails a lookup
whose server takes longer to answer, as one over a slow link can.

With another source after `dns` on the `hosts:` line of `/etc/nsswitch.conf`,
as `myhostname` or `files`, glibc goes on to it when the servers don't answer.
The lookup then fails as for a name that doesn't exist, `EAI_NONAME`, where
without one it fails with `EAI_AGAIN`.

On Windows Server 2025, a lookup whose one server never answered ended after
12 seconds, and failed as for a name that doesn't exist, `WSAHOST_NOT_FOUND`.
The connect timeout of the Schannel port, or of the Win32 port's plain socket,
cuts it short: the lookup is cancelled, and the connect fails with
`EBISU_SOCK_ERROR_TIMEOUT`.

FreeRTOS-Plus-TCP's DNS client asks one server at a time,
`ipconfigDNS_REQUEST_ATTEMPTS` times, 5 by default, each waiting
`ipconfigDNS_RECEIVE_BLOCK_TIME_TICKS`, 5 seconds by default, and goes on to
the end-point's next server after each that doesn't answer. In QEMU, with the
defaults and a server that never answered, a lookup ended after 25 seconds.
It fails with `pdFREERTOS_ERRNO_ENOENT`, as for a name that doesn't exist.
With `ipconfigUSE_IPv6`, the plain socket looks a name up for IPv6 too, after
IPv4: twice that. Its connect timeout doesn't cut a lookup short.

lwIP's DNS client asks one server at a time: `DNS_MAX_RETRIES` queries, 4 by
default, at once and then 1, 2 and 4 seconds in, as `DNS_TMR_INTERVAL`'s
second counts, and gives up on it 3 seconds after the last, 7 seconds in all.
It then goes on to the next of `DNS_MAX_SERVERS`, 2 by default, while it is
set. Each lookup starts again
from the first, so one that doesn't answer costs every lookup its time. On
the host, with servers that never answered, a lookup ended after 7 seconds for
one and 14 for two, with lwIP 2.0.2 to 2.2.1 alike, and failed with
`EAI_FAIL`. A lower `DNS_MAX_RETRIES` in `lwipopts.h` shortens it, for every
lookup: at 2, a server has 2 seconds, with one query sent again. lwIP's cache
answers a name it has kept, for as long as its answer's TTL, up to a week, with
no server at all. The lwIP socket's connect timeout doesn't cut a lookup
short.
