# TIO sample application on Windows

The [linux sample](../linux-sample/README.md) on the Win32 API, with the same
tasks, callbacks and command line. As the linux sample uses platform's POSIX
port, and its sockets of the ports the build picks, OpenSSL's there, it uses
its [Win32 port](../../platform/README.md#ports), and the same sockets, which
are Schannel's on Windows, set up the same way: both need nothing beyond what
Windows provides:

| | linux sample | win32 sample |
|---|---|---|
| sockets | BSD sockets | Winsock 2 |
| TLS | OpenSSL | Schannel, through SSPI, and crypt32 to check the certificate |
| tasks | pthreads | `_beginthreadex()` |
| Ctrl-C | `sigaction()` | `SetConsoleCtrlHandler()` |

## Build

It is built with mingw-w64, cross-compiling from Linux, and run under wine,
or on Windows with MSVC. From the root of the repository:

```sh
cmake --preset mingw
cmake --build --preset mingw
```

This makes `build/mingw/tio/win32-sample/win32app.exe`, with `libebisu_tio.dll`,
the DLLs of the libraries it links, and `state.json` beside it. The preset needs mingw-w64 (`mingw64-gcc` and
`mingw64-gcc-c++` on Fedora, `g++-mingw-w64-x86-64-posix` on Debian and
Ubuntu) and wine.

On Windows, with Visual Studio's C and C++ tools:

```sh
cmake --preset msvc
cmake --build --preset msvc
```

This makes `build/msvc/tio/win32-sample/Debug/win32app.exe`, with
`ebisu_tio.dll`, the DLLs of the libraries it links, and `state.json` beside
it. The preset names no generator, so CMake takes the newest Visual Studio it
finds.

The sample is built whenever `EBISU_BUILD_SAMPLES` is on and the target is
Windows, where the linux sample is not. It avoids GNU extensions in its own
code and links the Windows libraries by name, so a native MinGW build on
Windows should work too, but only mingw-w64's, cross-compiled, and MSVC's are
tested: the first under wine, with the Schannel port's test on Windows as
well, and MSVC's on Windows (see [Test](#test)).

## Use

Set up the application, thing type, trait, alias and owner on
https://developer.kii.com as the [linux sample's
README](../linux-sample/README.md) describes, and put your application's ID
and site in `KII_APP_ID` and `KII_APP_HOST` in `example.h`.

Then, from the directory `win32app.exe` is in (prefix the command with `wine`
on Linux):

```sh
win32app onboard --vendor-thing-id={vendor thing id} --password={password}
```

`--vendor-thing-id {id}` and `--password {password}`, with a space, work too.

The sample onboards the thing, then prints the actions of each command it
receives, and uploads `state.json`, from the directory it runs in, every
`UPDATE_PERIOD_SEC` seconds. Ctrl-C stops it, once both tasks have noticed:
the command task waits for the MQTT broker for up to `TO_RECV_SEC` seconds at a
time.

## TLS

[platform's Schannel port](../../platform/schannel/src/ebisu_schannel.c) drives Schannel itself, and keeps what it has received but
not yet returned between calls: TLS records come apart and together in any
pieces TCP likes, and the MQTT task reads one byte at a time.

- A connect looks the host up with `GetAddrInfoExW()` and tries its addresses
  in turn. `TO_SEND_SEC`, the send timeout, bounds the lookup and each attempt,
  and a lookup it cuts short is cancelled. On Windows Server 2025, an attempt
  the server refused failed some 2 seconds after it began, not at once: a
  connect to localhost, with nothing listening on `::1`, went on to
  127.0.0.1 only then.
- The handshake sends the host name as SNI. The protocol version is TLS 1.2,
  whatever older ones the system enables; with `SCHANNEL_CRED` that is the
  latest too.
- Windows' Schannel takes handshake messages of 32 kB, 0x8000 bytes, at most,
  unless `MessageLimitClient` in the registry raises that, up to 64 kB: a
  server whose Certificate message, its chain, is larger fails the handshake
  with `SEC_E_ILLEGAL_MESSAGE`. On Windows Server 2025, one of 32,562 bytes
  went through and one of 32,856 failed. Under wine, one of 38,652 went
  through.
- The server certificate must chain to a root in the Windows root store, be
  issued for the host name and be in date. Revocation is not checked.
  Under wine the root store is the CA bundle of the system wine runs on.
- A receive that times out returns `EBISU_SOCK_FAIL`, and
  its `recv_timed_out` tells the MQTT task it was a timeout, so it waits
  on instead of connecting again. The wait is a `select()`, rather than
  `SO_RCVTIMEO`, so that no `recv()` is ever cut short by the timeout: Winsock
  documents that as leaving the socket in an indeterminate state.
- The end of the stream, `EBISU_SOCK_OK` with 0 bytes, is a close_notify or the
  end of the TCP stream between records; a reset, or an end in the middle of a
  record, is a failure.
- Renegotiation is not supported: a server that asks for it gets a failed
  receive.

Wine's Schannel differs from Windows' in two ways the port deals with: it
accepts any certificate, so the port validates with crypt32, which wine
implements, rather than leave it to Schannel; and it reports a close_notify as
an empty record rather than `SEC_I_CONTEXT_EXPIRED`.

Under wine, every certificate refused with `0x80096004`
(`TRUST_E_CERT_SIGNATURE`), valid ones included, means a wine prefix whose
setup was cut short, so that crypt32 has no RSA provider to check signatures
with: one made by `wineboot` in a container build step, say, which ended before
`wineserver` had saved it. `wineserver -w` after `wineboot` waits for that.

## Test

`ctest --preset small-mingw` includes `schannel_socket`, which runs
[`tests/schannel/tls_test.py`](../../tests/schannel/tls_test.py):
`schannel_socket_test.c` calls the port's socket operations against
TLS servers on 127.0.0.1 whose ciphertext the script controls, covering large
and fragmented records, timeouts, resets, close_notify and refused
certificates. It needs Python 3.9 or later and the `openssl` command, makes a
wine prefix of its own under the build directory and removes it afterwards.
For the connect timeout, it holds lookups back with
[`lookup_gate.c`](../../tests/schannel/lookup_gate.c), which it builds with
the system's C compiler and preloads into wine, whose Winsock looks hosts up
with the C library's `getaddrinfo()`; without a compiler, those tests are
skipped.

CI runs the script on a Windows runner too, with `--windows`, so that the test
program, as cross-compiled above and as MSVC builds it, runs against Windows'
own Schannel, Winsock and DNS client: there, unlike under wine, a lookup the
port gives up on is cancelled. That is for a machine of the run's own, and an
administrator: until the test ends, its CA is in the machine's root store, and
a rule of the name resolution policy table sends the names whose lookups it
holds back to a DNS server of the script's own, on 127.0.0.1, which answers
them as late as `lookup_gate.c` would.
