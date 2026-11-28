# Upgrading

What an application has to change or check when it moves to a new major version
of ebisu. Fixes and additions that ask nothing of an application are left to
each version's [release notes](https://github.com/KiiPlatform/ebisu/releases).

## Breaking changes in 3.0

Compared with 1.3, the last 1.x release line. What 2.0 changed on the way is
included here: its development, tagged `v2.0.0-dev`, is part of master's
history, while 2.0.0 itself is released from `release/2.0`. 3.0 has not been
released yet, so this section follows `master`.

Every application changes how it gives ebisu its sockets and its system, and
most then have one more edit and a rebuild.

### Code that stops compiling

**Sockets and the system are objects, set with one call each.** In 1.x each
socket and task callback was set on its own, with a context pointer of its own.
In 3.0 a socket is an `ebisu_socket_t` and the system an `ebisu_system_t`, each
a pointer to a table of operations, in
[core](https://github.com/KiiPlatform/ebisu/blob/master/core/README.md).
Each operation gets the object as its first argument, in place of the context
pointer: embed the object in the struct that was the context, and get that back
with `EBISU_CONTAINER_OF()`.

```c
// 1.x
khc_sock_code_t cb_connect(void* sock_ctx, const char* host, unsigned int port)
{
    socket_context_t* ctx = (socket_context_t*)sock_ctx;
    ...
}
...
    tio_handler_set_cb_sock_connect_http(handler, cb_connect, &http_ctx);
    tio_handler_set_cb_sock_send_http(handler, cb_send, &http_ctx);
    tio_handler_set_cb_sock_recv_http(handler, cb_recv, &http_ctx);
    tio_handler_set_cb_sock_close_http(handler, cb_close, &http_ctx);

// 3.0, with ebisu_socket_t base as a member of socket_context_t
ebisu_sock_code_t cb_connect(ebisu_socket_t* self, const char* host, uint16_t port)
{
    socket_context_t* ctx = EBISU_CONTAINER_OF(self, socket_context_t, base);
    ...
}

static const ebisu_socket_ops_t socket_ops = {
    cb_connect, cb_send, cb_recv, cb_close, NULL
};
...
    http_ctx.base.ops = &socket_ops;
    // khc sends the handler's requests on the socket: see below.
    khc_init(&http);
    khc_set_socket(&http, &http_ctx.base);
    tio_handler_set_http(handler, &http.base);
```

ebisu keeps a pointer to each object, so it has to outlive what it is set on.
The samples' `sock_cb_init_context()` and system functions show the whole of it.
Initialize a table whole, as above: the operations it leaves out, such as the
optional `last_error` and `recv_wait` after `recv_timed_out`, are then `NULL`,
where in one assigned field by field they would be whatever the memory held.

| 1.x | 3.0 |
|---|---|
| `khc_set_cb_sock_connect()`, `_send()`, `_recv()` and `_close()` | `khc_set_socket()` |
| `kii_set_cb_http_sock_connect()`, `_send()`, `_recv()` and `_close()` | `khc_set_socket()` on the `khc_t` given to `kii_set_http()` |
| `kii_set_cb_mqtt_sock_connect()`, `_send()`, `_recv()` and `_close()` | `kmqtt_set_socket()` on the `kmqtt_t` given to `kii_set_mqtt()` |
| `tio_handler_set_cb_sock_connect_http()`, `_send_http()`, `_recv_http()` and `_close_http()` | `khc_set_socket()` on the `khc_t` given to `tio_handler_set_http()` |
| `tio_handler_set_cb_sock_connect_mqtt()`, `_send_mqtt()`, `_recv_mqtt()` and `_close_mqtt()` | `kmqtt_set_socket()` on the `kmqtt_t` given to `tio_handler_set_mqtt()` |
| `tio_updater_set_cb_sock_connect()`, `_send()`, `_recv()` and `_close()` | `khc_set_socket()` on the `khc_t` given to `tio_updater_set_http()` |
| `kii_set_cb_task_create()` and `kii_set_cb_delay_ms()` | `kii_set_system()` |
| `tio_handler_set_cb_task_create()` and `tio_handler_set_cb_delay_ms()` | `tio_handler_set_system()` |
| `tio_updater_set_cb_task_create()` and `tio_updater_set_cb_delay_ms()` | `tio_updater_set_system()` |

The operations' types replace the callback types `KHC_CB_SOCK_CONNECT`,
`KHC_CB_SOCK_SEND`, `KHC_CB_SOCK_RECV`, `KHC_CB_SOCK_CLOSE`,
`KII_CB_TASK_CREATE` and `KII_CB_DELAY_MS`, which are gone. Two arguments
changed type besides: the connect operation takes its port as a `uint16_t`, and
the delay its milliseconds as a `uint32_t`, which with arm-none-eabi GCC and
newlib is `unsigned long`. A function of the wrong type in an operations table is
an error in C++, and in C with GCC 14 or later. Older C compilers only warn, with
`-Wincompatible-pointer-types`: fix it all the same, as calling a function
through the wrong type is undefined.

The rest moved to `core` and was renamed, with no aliases for the old names:

| 1.x | 3.0 |
|---|---|
| `khc_socket_callback.h` | `ebisu_socket.h` |
| `khc_sock_code_t` | `ebisu_sock_code_t` |
| `KHC_SOCK_OK`, `KHC_SOCK_FAIL`, `KHC_SOCK_AGAIN` | `EBISU_SOCK_OK`, `EBISU_SOCK_FAIL`, `EBISU_SOCK_AGAIN` |
| `kii_task_code_t` | `ebisu_task_code_t` |
| `KII_TASKC_OK`, `KII_TASKC_FAIL` | `EBISU_TASK_OK`, `EBISU_TASK_FAIL` |
| `KII_TASK_ENTRY` | `EBISU_TASK_ENTRY` |

`kii_task_callback.h` remains for `KII_CB_TASK_EXIT` and
`KII_CB_TASK_CONTINUE`, which are still set with a function and a context
pointer each. The types above are in `ebisu_system.h`, which `kii.h` includes.

**kii and tio send their requests through an HTTP client the application sets
up.** In 1.x a `kii_t` held khc inside it, and took khc's socket and buffers
itself. In 3.0 an HTTP client is an `ebisu_http_t`, as core's `ebisu_http.h`
describes, which kii gives each request whole, so that a platform may give
another than khc. khc is one: set up a `khc_t` with `khc_init()`, give it its
socket with `khc_set_socket()`, and its buffers, its system and its logger if
the application sets them, then give its `base` to `kii_set_http()`,
`tio_handler_set_http()` or `tio_updater_set_http()`. A `kii_t`, a handler and
an updater each need a `khc_t` of their own, as each sends one request at a
time. `kii.h` and `tio.h` no longer include `khc.h`: include it where khc is
set up.

```c
khc_t http;
khc_init(&http);
khc_set_socket(&http, &http_ctx.base);
khc_set_system(&http, system);
khc_set_stream_buff(&http, stream_buff, sizeof(stream_buff));
khc_set_resp_header_buff(&http, resp_header_buff, sizeof(resp_header_buff));
tio_handler_set_http(handler, &http.base);
```

| 1.x | 3.0 |
|---|---|
| `kii_set_stream_buff()`, and `tio_handler_set_stream_buff()` and `tio_updater_set_stream_buff()` of 2.0 | `khc_set_stream_buff()` on the `khc_t` |
| `kii_set_resp_header_buff()`, and `tio_handler_set_resp_header_buff()` and `tio_updater_set_resp_header_buff()` of 2.0 | `khc_set_resp_header_buff()` on the `khc_t` |

**kii and tio connect to the MQTT broker through an MQTT client the
application sets up.** In 1.x a `kii_t` spoke MQTT itself, and took the MQTT
socket, its receive timeout and the buffer for messages. In 3.0 an MQTT client
is an `ebisu_mqtt_t`, as core's `ebisu_mqtt.h` describes, which the push task
connects, subscribes, publishes and waits with, so that a platform may give
another than kmqtt, ebisu's own, which speaks MQTT as 1.x's task did. Set up a
`kmqtt_t` with `kmqtt_init()`, give it its socket with that socket's receive
timeout with `kmqtt_set_socket()`, its buffer with `kmqtt_set_buff()`, and its
system with `kmqtt_set_system()`, then give its `base` to `kii_set_mqtt()` or
`tio_handler_set_mqtt()`. kmqtt times the keep-alive by its system's clock, and
the system set on kii or tio no longer reaches it. A `kii_t` and a handler each
need a `kmqtt_t` of their own. `kii.h` and `tio.h` don't include `kmqtt.h`:
include it where kmqtt is set up.

```c
kmqtt_t mqtt;
kmqtt_init(&mqtt);
kmqtt_set_socket(&mqtt, &mqtt_ctx.base, 15);
kmqtt_set_buff(&mqtt, mqtt_buff, sizeof(mqtt_buff));
kmqtt_set_system(&mqtt, system);
tio_handler_set_mqtt(handler, &mqtt.base);
```

| 1.x | 3.0 |
|---|---|
| `kii_set_mqtt_buff()`, `tio_handler_set_mqtt_buff()` | `kmqtt_set_buff()` on the `kmqtt_t` |
| `kii_set_mqtt_to_sock_recv()`, `tio_handler_set_mqtt_to_sock_recv()` | the third argument of `kmqtt_set_socket()`, a `uint32_t` where 1.x took an `unsigned int` |

**`kii_bool_t`, `tio_bool_t` and `jkii_boolean_t` are gone, for C99's
`bool`.** khc and core take `bool` already, and `kii.h`, `tio.h` and `jkii.h`
include `stdbool.h`. Every callback returning one, the task continue callback
and tio's action and push callbacks, now returns `bool`, and every function
taking or returning one, and every field, is `bool`: `jkii_field_t`'s and
`jkii_primitive_t`'s `boolean_value` among them. Replace the names, with no
aliases for them:

| 1.x | 3.0 |
|---|---|
| `kii_bool_t`, `tio_bool_t`, `jkii_boolean_t` | `bool` |
| `KII_TRUE`, `JKII_TRUE` | `true` |
| `KII_FALSE`, `JKII_FALSE` | `false` |

With GNU sed, for each source file:

```
sed -i -e 's/\b\(kii\|tio\)_bool_t\b/bool/g' -e 's/\bjkii_boolean_t\b/bool/g' \
    -e 's/\bJ\?KII_TRUE\b/true/g' -e 's/\bJ\?KII_FALSE\b/false/g' app.c
```

A comparison such as `== KII_TRUE` or `== JKII_TRUE` becomes `== true`, which
means the same for a `bool`.

**Every type's name ends in `_t`, and the updater's setters are named as the
handler's.** khc's types and three of kii's MQTT task's had none, and
`tio_updater_t` named three setters otherwise than `tio_handler_t` names the
same ones. Replace the names, with no aliases for them:

| 1.x | 3.0 |
|---|---|
| `khc` | `khc_t` |
| `khc_code`, `khc_state` | `khc_code_t`, `khc_state_t` |
| `kii_mqtt_task_state`, `kii_mqtt_error`, `kii_mqtt_task_info` | `kii_mqtt_task_state_t`, `kii_mqtt_error_t`, `kii_mqtt_task_info_t` |
| `tio_updater_set_cb_error()` | `tio_updater_set_cb_err()` |
| `tio_updater_set_buff()` | `tio_updater_set_http_buff()` |

With GNU sed, for each source file:

```
sed -i -e 's/\b\(khc_code\|khc_state\)\b/\1_t/g' \
    -e 's/\bkii_mqtt_\(task_state\|error\|task_info\)\b/kii_mqtt_\1_t/g' \
    -e 's/\bkhc\( *\*\)/khc_t\1/g' -e 's/sizeof(khc)/sizeof(khc_t)/g' \
    -e 's/\btio_updater_set_cb_error\b/tio_updater_set_cb_err/g' \
    -e 's/\btio_updater_set_buff\b/tio_updater_set_http_buff/g' app.c
```

which leaves a `khc` declared as a variable, `khc http;`, to change by hand to
`khc_t http;`: the compiler names each. `TIO_TASK_NAME_UPDATE_STATE` is a
macro for the name, as `KII_TASK_NAME_MQTT` is, where it was an array of
`char`.

**jkii's tokens are gone.** jkii parses with coreJSON, which needs no token
array, so `jkii_token_t`, `jkii_resource_t`, `JKII_CB_RESOURCE_ALLOC` and
`JKII_CB_RESOURCE_FREE` are gone, and what took them:

| 1.x | 3.0 |
|---|---|
| `jkii_parse(json, len, fields, &resource)` | `jkii_parse(json, len, fields)` |
| `jkii_validate_root_object(json, len, &resource)` | `jkii_validate_root_object(json, len)` |
| `jkii_parse_with_allocator()`, `jkii_validate_root_object_with_allocator()` | `jkii_parse()`, `jkii_validate_root_object()` |
| `kii_set_json_parser_resource()`, `kii_set_cb_json_parser_resource()` | nothing: delete the call |
| `tio_handler_set_json_parser_resource()`, `tio_handler_set_cb_json_parser_resource()` | nothing: delete the call |
| `tio_updater_set_json_parser_resource()`, `tio_updater_set_cb_json_parser_resource()` | nothing: delete the call |

`JKII_ERR_TOKENS_SHORTAGE` and `JKII_ERR_ALLOCATION` went with them, and the
memory the tokens took can go too. `jkii.h` no longer includes `jsmn.h`, which
isn't installed, so code that used jsmn's names through it, such as
`jsmntok_t` or `jsmn_parse()`, has to have jsmn of its own.

**Request headers are lines in a buffer, not a list.** khc took them as a
`khc_slist_t`, and kii allocated one node and a copy of each header, with
`malloc()` or with allocators given to `kii_set_cb_slist_resource()`. In 3.0
khc takes the headers as lines one after the other, each with its CRLF, and kii
writes them in a buffer of the application's, or in one it allocates for the
request. `khc_slist_t`, `KHC_CB_SLIST_ALLOC`, `KHC_CB_SLIST_FREE`,
`khc_cb_slist_alloc()`, `khc_cb_slist_free()`, `khc_slist_append()`,
`khc_slist_append_using_cb_alloc()`, `khc_slist_free_all()` and
`khc_slist_free_all_using_cb_free()` are gone, and what took them:

| 1.x | 3.0 |
|---|---|
| `khc_set_req_headers(&http, list)` | `khc_set_req_headers(&http, "A: 1\r\nB: 2\r\n", length)` |
| `kii_set_cb_slist_resource()` | `kii_set_req_header_buff(&kii, buff, size)`, or delete the call |
| `tio_handler_set_cb_slist_resource()` | `tio_handler_set_req_header_buff(&handler, buff, size)`, or delete the call |
| `tio_updater_set_cb_slist_resource()` | `tio_updater_set_req_header_buff(&updater, buff, size)`, or delete the call |

An application that gave allocators to keep the headers off the heap, as 1.x's
samples did with a pool, gives a buffer instead: 1024 bytes are enough for
kii's headers and a token's renewal. Deleting the call has kii allocate one of
`KII_REQ_HEADER_BUFF_SIZE` bytes for each request, one allocation where there
was one for each header and its copy.

**`kii_set_mqtt_to_sock_send()` and `tio_handler_set_mqtt_to_sock_send()` are
gone.** Delete the call. They stored a value nothing read, in 1.x as well, so
this changes nothing at run time. An MQTT socket still needs a send timeout,
which is the application's to set in its socket, as the samples do.

**The push task's message callback is set on its own, and gets the whole
message.** In 1.x `kii_start_push_task()` took the callback, which got the
payload alone. In 3.0 `kii_set_cb_mqtt_message()` sets it, before the task is
started, and it gets a `kii_mqtt_message_t`: the topic, the payload, the QoS, the
retain and DUP flags, and the packet identifier. `KII_PUSH_RECEIVED_CB` is gone,
with no alias.

```c
// 1.x
void push_received_cb(const char* message, size_t message_length, void* userdata)
{
    handle(message, message_length);
}
...
    kii_start_push_task(&kii, 300, push_received_cb, &ctx);

// 3.0
void message_cb(const kii_mqtt_message_t* message, void* userdata)
{
    handle(message->payload, message->payload_length);
}
...
    kii_set_cb_mqtt_message(&kii, message_cb, &ctx);
    kii_start_push_task(&kii, 300);
```

A call with the callback has two arguments too many for 3.0, which GCC and Clang
refuse, as C++ does. A compiler that only warns, as MSVC does for C, builds a
call that starts no task: without a message callback, `kii_start_push_task()`
returns `KII_ERR_FAIL`, as it did for a `NULL` one. tio's push callback, set by
`tio_handler_set_cb_push()`, still gets the payload alone.

**`stdio.h` no longer comes with ebisu's headers.** In 1.x `khc.h`, which
`kii.h` and `tio.h` include, included it without using it. In 3.0 it doesn't,
so code that calls `printf()` or uses `FILE` with only ebisu's headers included
has to include `stdio.h` itself. The compiler names each place, as an implicit
declaration of the function.

### Values whose type changed

These still compile. Check anything that depends on their width: format
strings, pointers to them, and narrower variables they are stored in.

| Where | What | 1.x | 3.0 |
| --- | --- | --- | --- |
| `khc_get_status_code()`, `kii_get_resp_status()` | result | `int` | `uint16_t` |
| `khc_method_can_have_body()` | result | `int` | `bool` |
| `khc_enable_insecure()` | `enable_insecure` | `int` | `bool` |
| `kii_start_push_task()` | keep-alive | `unsigned int` | `uint32_t` |
| `tio_handler_set_keep_alive_interval()`, `tio_updater_set_interval()` | interval | `size_t` | `uint32_t` |
| `jkii_field_t`, `jkii_primitive_t` | `int_value` | `int` | `int32_t` |
| `jkii_field_t`, `jkii_primitive_t`, `tio_action_value_t` | `long_value` | `long` | `int64_t` |
| `kii_mqtt_endpoint_t` | `port_tcp`, `port_ssl` | `unsigned int` | `uint16_t` |
| `kii_mqtt_endpoint_t` | `ttl` | `unsigned long` | `uint32_t` |

Print the fixed-width ones with `PRId32`, `PRId64` and `PRIu32`, or a cast. A
`size_t` passed for an interval is converted at the call, so on 64-bit hosts a
value above `UINT32_MAX` is cut down before anything can check it.

### Rebuild everything

- The layouts of `khc_t`, `kii_t`, `kii_author_t`, `kii_mqtt_endpoint_t`,
  `tio_handler_t` and `tio_updater_t` changed. Code built against 1.x's headers
  can't use 3.0's libraries.
- The libraries are `libebisu_khc`, `libebisu_jkii`, `libebisu_kii` and
  `libebisu_tio`, all `.so.3.0`, with `libebisu_core` below them, where 1.x's
  were `libkhc`, `libjkii`, `libkii` and `libtio`, and `libkhc` and `libjkii`
  had no version in their soname, and the new `libebisu_kmqtt`. Linking them is
  under Building.
- The soname has the major and the minor version, as a minor release may
  change the ABI: an application allocates `khc`, `kii_t`, `tio_handler_t` and
  the like itself, at the size its headers gave them, and a minor release may
  add to them. Rebuild the application against each minor release, 3.1 after
  3.0; one built against 3.0 doesn't load 3.1's libraries. A patch release,
  3.0.1, keeps the ABI and the soname, and every 3.x keeps the API.
- The shared libraries export only what the public headers declare. Code that
  called anything else in them, such as `_extract_content_length()` or
  `_get_anonymous_token()`, no longer links.
- `kii_t`, `tio_handler_t` and `tio_updater_t` are about 1 KB larger on
  x86-64, and `kii_author_t` goes from 256 to 384 bytes with `refresh_token`.
  Check any static memory or task stack that holds one.
- A device that saved a `kii_author_t` as bytes can read 1.x's into a zeroed
  3.0 one: `author_id` and `access_token` keep their offsets, and `refresh_token`
  comes after them.

### Building

Without CMake, as a vendor's build usually does:

- Add `core/src/*.c`, `kii/kii_clock.c` and `kii/kii_session.c` to the
  sources, and `core/include` to the include path.
- Add `kmqtt/src/*.c` to the sources, and `kmqtt/include` to the include path,
  for the MQTT client kii's push task drives, which speaks MQTT as 1.x's task
  did.
  A port, for a system ebisu has one for, is under `platform/`.
- `jkii/libs/jsmn` is gone. Leave `jkii/libs/jsmn/jsmn.c` out, and put
  `jkii/libs` on the include path of jkii's sources, whose `jkii_core_json.c`
  compiles coreJSON under names of jkii's own. Don't build
  `jkii/libs/coreJSON/core_json.c` itself as well, which would be a second copy
  that nothing calls.
- The sources now include a generated `ebisu_version.h`. Write it with
  `version/ebisu_version.sh <output>` and put it on the include path, as the
  Makefiles of the embedded samples do.
- `tio/wiced-sample` is gone. It was only a sample, and nothing in the libraries
  depends on it.
- `ERRNO_HACK_NEEDED` does nothing. With it, 2.0's jkii defined `errno`, for a
  C library whose `errno.h` declares none; jkii no longer reads `errno`, and
  defines it no more.

With CMake:

- CMake 3.15 is the minimum, up from 3.12. The presets need 3.21.
- There is one project, at the root of the repository. The `CMakeLists.txt` of
  `jkii`, `khc`, `kii` and `tio` no longer build on their own: configure from
  the root, or `add_subdirectory()` it.
- Added with `add_subdirectory()`, ebisu builds what the project's
  `BUILD_SHARED_LIBS` says, static libraries if it says nothing, as CMake does:
  it declares that option, on by default, only when configured from its own
  root, so that it no longer makes the project's own libraries shared.
- ebisu asks git for its version only at the top of a git working tree: its own
  repository, a clone, a worktree or a submodule of it. Copied into another
  project's repository, 1.3 took that project's tags for its own; 3.0 builds as
  0.0.0 and warns, as it does in a clone made without the tags. For a copy like
  that, write the version into `version/VERSION`, as `3.0.0`: when that file is
  there, it says the version over git, for `version/ebisu_version.sh` too.
- The Makefiles at the root, in each component, in `tio/linux-sample` and in the
  tests are gone. See Building in the [README](./README.md#building). The cc3200
  and gt202 samples keep theirs, in `legacy/`, where the two have moved from
  `tio/`.
- `tio/arm-toolchain.cmake`, for armv5t with soft floating point, and
  `tio/README.ARM.mkd` are gone. `cmake/arm-linux-gnueabihf.cmake` cross-compiles
  for armv7-a with hard floating point; see Building in the
  [README](./README.md#building) for another ARM target.
- `KHC_TRACE`, which 1.x had on and printed every request and response to
  stdout, bodies, tokens and passwords included, is gone, as is `TIO_TRACE`.
  `khc_set_logger()` takes a logger instead, on the `khc_t` given to kii or
  tio: at `EBISU_LOG_DEBUG`, it gets each request's and response's lines and
  headers, credentials included, but not their bodies. `kii_set_logger()`,
  `tio_handler_set_logger()` and `tio_updater_set_logger()` take one for what
  kii and tio log themselves, which isn't khc's.

Linking:

- Link `-lebisu_tio` where 1.x linked `-ltio`, and likewise for the others,
  with no aliases for the old names.
- Each library holds its own code alone, and links the ones below it. In 1.x,
  `libkii` held khc's and jkii's code too, and `libtio` all of it, so `-ltio` was
  enough. Against the static libraries, or calling any of them directly, link
  them all, in this order: `-lebisu_tio -lebisu_kii -lebisu_kmqtt -lebisu_khc
  -lebisu_jkii -lebisu_core`.
- kii links neither khc nor kmqtt, which the application gives it: link each
  where it is set up.
- The CMake package's targets, `ebisu::tio` and the others, and the pkg-config
  files, `ebisu-tio` and the others, keep their names, and bring in what each
  library links. `ebisu::kii` and `ebisu-kii` no longer bring in khc: add
  `ebisu::khc` or `ebisu-khc`, and `ebisu::kmqtt` or `ebisu-kmqtt`, which are
  new.

### Behaviour changes

All of this compiles unchanged. Most of it is ebisu reporting what it used to
hide, so an application can meet errors it has never had to handle.

Starting tasks:

- `tio_updater_start()` returns `TIO_ERR_FAIL` until `tio_updater_set_interval()`
  has set an interval above 0. 1.x uploaded as fast as it could instead.
- `kii_start_push_task()` and `tio_handler_start()` refuse a keep-alive above
  65535, with `KII_ERR_FAIL` and `TIO_ERR_FAIL`. 1.x sent the broker the value
  cut down to 16 bits.
- With a keep-alive above 0, kmqtt refuses to connect with a receive timeout
  of 0, the default, or one not below the keep-alive, and the push task ends
  with the new `KII_MQTT_ERR_CLIENT`. Give `kmqtt_set_socket()` the MQTT
  socket's own. 1.x ran the task with either, and as it sends PINGREQ between
  receives, on an idle connection one came late or not at all: the broker
  closed the connection after one and a half keep-alives, and the task
  connected again. tio's keep-alive is 300 seconds unless set, so a tio
  application that never set the timeout now has its handler's task end as it
  first connects.
- The result of the system's `task_create` counts, so it has to return
  `EBISU_TASK_OK` when it succeeds. Anything else makes `kii_start_push_task()`
  return the new `KII_ERR_CREATE_TASK` and `tio_handler_start()` return
  `TIO_ERR_CREATE_TASK`, where 1.x ignored it and reported success. No system,
  or one without a `task_create`, gives the same codes, and
  `TIO_ERR_CREATE_TASK` from `tio_updater_start()`.

- `kii_start_push_task()`, `tio_handler_start()` and `tio_updater_start()` return
  `KII_ERR_FAIL` or `TIO_ERR_FAIL` if something the task uses isn't set: the
  callback they are given, or for tio the state reader, the system's
  `delay_ms`, the HTTP client, the MQTT client or one of its operations, or the
  buffer set by `kii_set_buff()` or tio's. 1.x started a task that crashed on
  reaching it. Of the HTTP client they check only that it is set and can
  perform a request: what khc needs of its own, its socket among them, khc
  checks for each request, which then fails with `KII_ERR_FAIL`, as the task's
  requests are tried again. Of the MQTT client likewise: what kmqtt needs of
  its own, kmqtt checks as the task connects, which then ends, with
  `KII_MQTT_ERR_CLIENT` for a socket not set or without one of its operations,
  and `KII_MQTT_ERR_INSUFFICIENT_BUFF` for a buffer not set or too small for
  CONNECT.
- They return the same while the task of an earlier start is still running,
  where 1.x started a second one on the same sockets and buffers. It stops
  running just before its exit callback, which can start it again. A task ended
  any other way, such as by killing its thread, needs `kii_init()`,
  `tio_handler_init()` or `tio_updater_init()` before starting again.

The push task:

- It closes its MQTT connection before calling the exit callback. An exit
  callback that closes it too now closes it twice, so it should only free what
  it owns. On a connection the broker accepted, it sends DISCONNECT first, as
  1.x never did. So it does before connecting again when the broker accepted
  the connection but refused the subscription, so that the broker discards the
  will, if there is one, where 1.x closed the connection and the broker
  published it.
- It enters a state for each operation of the MQTT client, as the
  `kii_mqtt_task_info_t` given to the continue and exit callbacks says:
  `KII_MQTT_ST_SOCK_CONNECT` for the connection, CONNECT and CONNACK,
  `KII_MQTT_ST_RECV_SUBACK` for SUBSCRIBE and SUBACK, and
  `KII_MQTT_ST_RECV_READY` for receiving messages, PINGREQ and PUBACK.
  `KII_MQTT_ST_SEND_CONNECT`, `KII_MQTT_ST_RECV_CONNACK`,
  `KII_MQTT_ST_SEND_SUBSCRIBE`, `KII_MQTT_ST_RECV_MSG` and
  `KII_MQTT_ST_SEND_PINGREQ` keep their values, and are never entered. The
  detail of `KII_MQTT_EVENT_SEND_FAILED` and `KII_MQTT_EVENT_RECV_FAILED` is
  one of the states entered, the operation's. A callback that watched for the
  others, as to count PINGREQs, sees none.
- A network failure while installing push or fetching the endpoint is tried
  again, where 1.x ended the task. An application no longer sees the exit
  callback for these, and needn't restart the handler.
- It speaks MQTT 3.1.1, where 1.x spoke 3.1. Kii Cloud's broker takes both. For
  a broker with nothing later than 3.1, which refuses CONNECT with return code
  1, set 3.1 with `kii_set_mqtt_version()` or `tio_handler_set_mqtt_version()`.
- It reconnects when a PINGREQ is still unanswered by the time the next is due.
  1.x only noticed a dead connection when sending failed, so a device on a link
  too slow to answer within the keep-alive interval now reconnects.
- Failed attempts back off, from about a second up to five minutes, where 1.x
  tried every second or two. A device can take up to five minutes to come back
  after a long outage. A connection that stays subscribed for 30 seconds starts
  the waits again; one lost sooner counts as one more failure.
  After 8 failures in a row the task asks for the endpoint again.
  `kii_set_mqtt_retry_wait_max()` and `tio_handler_set_mqtt_retry_wait_max()`
  set another longest wait.
- It reconnects on what MQTT 3.1.1 doesn't allow a broker to send, as MQTT has
  a client do, where 1.x dropped it and went on, or took it:
  - a packet whose type has other flags than MQTT gives it, or that a client
    which only subscribes never gets, such as a PUBACK or a second CONNACK;
  - a remaining length written in more bytes than it takes;
  - a CONNACK with reserved acknowledge flags, or with Session Present on a
    refusal or for a clean session;
  - a SUBACK with a reserved return code, or granting a higher QoS than asked
    for;
  - a message with DUP at QoS 0, or a packet identifier of 0 at QoS 1;
  - a message whose topic is empty, or holds a wildcard, U+0000 or ill-formed
    UTF-8, or which has no room for its topic or packet identifier.

  `KII_MQTT_EVENT_UNEXPECTED_PACKET`, `KII_MQTT_EVENT_MESSAGE_MALFORMED` and
  `KII_MQTT_EVENT_RECV_FAILED` tell which.

Commands in tio:

- Results the server refuses are reported as `TIO_ERR_RESP_STATUS`, through the
  error callback and from `tio_handler_handle_command()`. 1.x reported nothing.
  The action has already run by then.
- A command with an empty alias or action object, or with an action value jkii
  can't parse, is `TIO_ERR_PARSE_JSON` and doesn't reach the action callback.
- So is a command with an alias or an action that isn't an object, or an alias
  whose actions aren't an array. 1.x took one for the end of its array: it ran
  the actions before it, dropped those after it, and sent their results as
  those of the whole command.
- A malformed command is refused whole, before any of its actions reaches the
  callback of `tio_handler_handle_command()` or of
  `tio_handler_parse_command()`, wherever the malformed part is. 1.x ran the
  actions before it, and sent no result for them.

kii:

- A buffer set with `khc_set_stream_buff()` or `khc_set_resp_header_buff()` on
  the `khc_t` given to kii, where 1.x had `kii_set_stream_buff()` and
  `kii_set_resp_header_buff()`, is used by every request from then on, until it
  is set again, so it has to stay valid, and be used for nothing else, while the
  `kii_t` is in use. 1.x used it only when it was set between
  `kii_api_call_start()` and `kii_api_call_run()`, gave every other request
  buffers of khc's own, and said it could be freed once the setter returned. Set
  `NULL` before freeing it. A `tio_handler_t` and a `tio_updater_t` each have a
  `khc_t`, and can't share one, nor its buffers: their tasks would use them at
  once.
- After `kii_auth_thing()`, `kii_register_thing()`, `kii_ti_onboard()` and
  `kii_get_mqtt_endpoint()` succeed, the buffer set by `kii_set_buff()` is
  cleared, as khc clears its stream buffer after each request, and
  `kii_get_resp_body_length()` is 0:
  their requests and responses held a password, tokens or MQTT credentials. 1.x
  left the response there. One that refused the request stays, as it says why.
- A request whose body kii holds whole in its buffer, every request but a state
  or an object body streamed through a callback of the application's, is sent
  with `Content-Length` rather than `Transfer-Encoding: chunked`. A streamed body
  is still chunked.
- `kii_set_site()` takes the host name of the application's site. 1.x also
  took `"US"`, `"SG"`, `"EU"` and `"CN3"` for hosts it knew, which are now taken
  as host names themselves: pass the host instead. `"JP"` still gives
  `"api-jp.kii.com"`, the public site. `tio_handler_set_app()` and
  `tio_updater_set_app()`, which pass theirs on, took them too.
- With a system set by `khc_set_system()` on the `khc_t` given to kii or tio, a
  request whose socket returns `EBISU_SOCK_AGAIN` waits 10 ms with the system's
  `delay_ms` before calling it again, where 1.x called it again at once. The
  system set by `kii_set_system()`, `tio_handler_set_system()` or
  `tio_updater_set_system()` is kii's and tio's own, for their tasks: set khc's
  as well. khc also times the request timeout set by `kii_set_request_timeout()`
  and tio's by that system's clock, and fails each request without one.
- `kii_get_mqtt_endpoint()` fails on a port outside 0 to 65535, or a TTL that is
  negative or above `UINT32_MAX`.
- `kii_ti_put_firmware_version()` escapes the version, as onboarding always has.
  A caller that escaped it first should stop.
- A request whose path would hold an ID or a name the application gave, or the
  thing's own ID, of anything but letters, digits, `.`, `_`, `-` and `$`, or
  one that is empty, `.` or `..`, fails with `KII_ERR_FAIL`, sending nothing:
  bucket, object and topic names and IDs, scope IDs, a thing ID given to
  `kii_send_push_message_to_thing()`, an installation ID, and a server code
  version or endpoint name. Every request also fails so, sending nothing, with
  an application ID of anything but letters and digits, or none. Kii's IDs and
  names are made of those characters; 1.x put whatever it was given into the
  path, and a `/`, `?` or `#` in one sent the request to another path.
- `kii_api_call_append_header()` returns `KII_ERR_TOO_LARGE_DATA` for a header
  that doesn't fit in what is left of the request header buffer, and logs its
  name at `EBISU_LOG_WARNING`. 1.x took any length, on the stack of the task
  calling it. A session's renewal of the token, during a request, writes its
  headers after the request's in the same buffer: one that doesn't fit leaves
  the caller the request's 403, as any failed renewal does.
- `kii_api_call_start()` returns `KII_ERR_TOO_LARGE_DATA`, sending nothing, for
  a path of 256 bytes or more or a method of 16 or more, and so do
  `kii_execute_server_code()` and `kii_execute_server_code_version()` for an
  endpoint whose path, with the application's ID and the version, comes to 256
  bytes or more. 1.x sent the request all the same, to the wrong path.
- A path, a method or a host with a space or a control character in it, a CR
  or LF among them, fails the call with `KII_ERR_FAIL`, sending nothing: one
  passed to `kii_api_call_start()`, a normalizer's host, or what kii puts in a
  path from the application: a bucket's or topic's name, an object's ID, a
  server code endpoint and its version. So does a header given to
  `kii_api_call_append_header()` with a CR or LF in its key or value. A path
  that has to carry such a byte percent-encodes it. 1.x sent the request with
  its line, or its headers, broken where the byte was.
- A response's body can be at most one byte shorter than the buffer set by
  `kii_set_buff()`. One that fills the buffer exactly, which 1.x took, is too
  large. The body is still read by `kii_get_resp_body_length()`, not as a
  string.
- A response too large for the buffer set by `kii_set_buff()` is
  `KII_ERR_TOO_LARGE_DATA`, and `TIO_ERR_TOO_LARGE_DATA` in tio. In 1.x it was
  `KII_ERR_WRITE_CALLBACK` and `TIO_ERR_WRITE_CALLBACK`. `KII_ERR_WRITE_CALLBACK`
  stays for a write callback given to `kii_download_object_body()`, and
  `TIO_ERR_WRITE_CALLBACK` stays defined but isn't returned.
- `kii_get_etag()` gives the ETag whole or not at all. When it can't be whole,
  `kii_get_object()`, `kii_post_object()`, `kii_put_object()` and
  `kii_patch_object()` return `KII_ERR_TOO_LARGE_DATA`, though the object was
  read or written, and `kii_post_object()` still gives its ID. That happens for
  an ETag longer than `KII_ETAG_MAX_SIZE - 1` bytes, and for a 2xx response
  with no ETag read and a header skipped for being longer than the HTTP client
  has room for, khc's buffer set by `khc_set_resp_header_buff()`. 1.x gave the
  first 63 bytes of a longer
  ETag, and nothing for a header it skipped. An empty ETag passed to
  `kii_put_object()` or `kii_patch_object()` sends no `If-Match`, so the update
  wasn't conditional, as its caller meant it to be.
- `kii_get_etag()` gives the last response's ETag until another response comes,
  and can be given as it is to `kii_put_object()` and `kii_patch_object()`. A
  request that gets no response, failing to connect, send or receive, leaves
  it, for the request to be tried again with it. 1.x emptied it as each call
  started, before the call read its ETag: given straight from `kii_get_etag()`,
  the update sent no `If-Match`, and a call that failed left none to try again
  with.
- `kii_download_object_body()` gives its write callback the body of a 2xx
  response alone. The body of any other response is read into the buffer set
  by `kii_set_buff()`, as for the calls without a callback, cut short if it
  doesn't fit, and the call returns `KII_ERR_RESP_STATUS` as before. 1.x gave
  the callback every body, so an error's JSON was written where the object's
  body was to go.

khc, which kii and tio report in their own codes:

- A connection that closes before the response ends is `KHC_ERR_SOCK_RECV`. In
  1.x, `khc_perform()` didn't return if that happened during the headers, and
  returned `KHC_ERR_OK` short of a `Content-Length` and `KHC_ERR_FAIL` in a
  chunked body.
- A response khc can't read is `KHC_ERR_INVALID_RESPONSE`, a new code, and
  `KII_ERR_INVALID_RESPONSE` and `TIO_ERR_INVALID_RESPONSE` above it. It covers
  the following, all but what is wrong in the chunks refused before any of the
  body is written:
  - an invalid `Content-Length`;
  - a `Transfer-Encoding` whose final coding isn't `chunked`;
  - `Content-Length` headers that disagree;
  - `Transfer-Encoding: chunked` together with a `Content-Length`, or in an
    HTTP/1.0 response, which 1.x read as chunks;
  - an invalid chunk size, a size followed by whitespace with no extension
    after it among them, or a chunk whose data isn't followed by a CRLF, which
    1.x skipped two bytes after whatever they were;
  - a first line that isn't an HTTP/1.x status line, which 1.x returned as
    `KHC_ERR_FAIL`, or one 1.x took that isn't one: another version, a code
    that isn't three digits followed by a space or the line's end, or a
    control character in the reason phrase;
  - a header that isn't one, which 1.x gave the header callback as it came:
    one whose name isn't a token, with no colon or with whitespace before it,
    one that starts with a space or a tab, continuing the line before in the
    obsolete line folding, or one whose value holds a control character, a
    NUL, a CR or an LF among them. That goes for a header too long for the
    buffer, which is still skipped, and for an interim response's headers.

  `KHC_ERR_HEADER_CALLBACK` is only ever the header callback's own failure, and
  `KHC_ERR_FAIL` is a request khc didn't make.
- A response ends at its `Content-Length`, or after the trailers of a chunked
  body, and `khc_perform()` then closes the connection. In 1.x it read on until
  the server closed it, so a server that was slow to close turned a whole
  response into `KHC_ERR_SOCK_RECV`, and whatever came after the body reached
  the write callback. A response to `HEAD`, a `204` and a `304` end with their
  headers. A body with neither a length nor chunks still ends with the
  connection.
- A socket that fails to close no longer changes a request's result: a response
  read whole is `KHC_ERR_OK`, and a request that failed keeps its failure. In
  1.x it was `KHC_ERR_SOCK_CLOSE`, which kii and tio reported as a failure to
  connect. That code, `KII_ERR_SOCK_CLOSE` and `TIO_ERR_SOCK_CLOSE` stay defined
  but aren't returned, and `khc_get_close_failed()` says whether it happened.
- A `Content-Length` or `Transfer-Encoding` header too long for the buffer set
  by `khc_set_resp_header_buff()` is `KHC_ERR_TOO_LARGE_DATA`, and
  `KII_ERR_TOO_LARGE_DATA` and `TIO_ERR_TOO_LARGE_DATA` above it. In 1.x it was
  `KHC_ERR_HEADER_CALLBACK`. Any other header too long is still skipped, and
  `khc_get_resp_header_skipped()` says whether one was.
- `khc_perform()` returns `KHC_ERR_FAIL`, without connecting, if a socket
  callback, the write callback or the header callback isn't set. 1.x crashed on
  reaching it.
- `khc_perform()` returns `KHC_ERR_FAIL`, without connecting, for a response
  header buffer or a stream buffer set with a size of 0. 1.x didn't bound reads
  into a header buffer of size 0 by it, and ended a body early with a stream
  buffer of size 0.
- `khc_set_host()`, `khc_set_path()` and `khc_set_method()` return
  `KHC_ERR_FAIL` for a space or a control character, leaving what was set, and
  `khc_perform()` returns `KHC_ERR_FAIL`, without connecting, for a request
  header with a CR or LF in it. 1.x sent them as they were.
- `khc_perform()` starts each request afresh, as `khc_reset_except_request()`
  does, so the same request can be performed again without it. 1.x read the
  next response with what the last one had left behind, and could end its body
  early, returning `KHC_ERR_OK`. A status code and the other results of the
  last request are now cleared when the next `khc_perform()` starts, even when
  it fails before reaching the server.
- A write callback that returns more than it was given fails the request with
  `KHC_ERR_WRITE_CALLBACK`, as `KHC_CB_WRITE` says, wherever it is called. 1.x
  failed it only for a body's first part, read with the headers, and took it
  for the rest, counting the more as received: a `Content-Length` body could
  end early with `KHC_ERR_OK`.
- A response the server sends before the request's body is sent whole, as a
  401 or a 413 the server then closes the connection after, is read and
  returned, with its status code, rather than lost to the send that found the
  connection closed, which 1.x returned as `KHC_ERR_SOCK_SEND`: khc looks for
  it with the socket's `recv_wait`, as RFC 9112 asks of a client, and stops
  sending the body. The read callback isn't asked for the rest of the body.
  Without `recv_wait`, khc sends the whole request first, as 1.x did.
- GET, HEAD and DELETE send no body, and don't call the read callback.
- Each chunk of a request body is sent with its size line and CRLF, from the
  stream buffer. 1.x sent the three separately. The read callback is offered
  what is left of the stream buffer less room for those, a few bytes, rather
  than all of it, and a stream buffer with no room for data, of 5 bytes or
  fewer, is `KHC_ERR_TOO_LARGE_DATA`. A read callback that returns more than it was
  asked for is `KHC_ERR_READ_CALLBACK`, a new code, and `KII_ERR_FAIL` in kii.
- A request goes out from the stream buffer, a buffer at a time: its head, the
  request line and the headers, and as much of the body as fits after it, so
  that a small request is one send, over TLS one record. 1.x sent each line,
  and each header's CRLF, in a send of its own, and a socket without
  `TCP_NODELAY` held each back until the server acknowledged the one before,
  which a server may delay, by 40 ms on Linux. The read callback is asked
  again until the buffer is full or the body ends, before what it gave is
  sent, rather than once for each send, and a request whose read callback
  fails before the first send sends nothing. `khc_perform()` clears a stream
  buffer set with `khc_set_stream_buff()` before it returns, as the head's
  credentials go through it, as it cleared one it allocated.
- Request lines carry the path, as in `POST /path HTTP/1.1`, with the host in the
  `Host` header, which is what a server expects. 1.x sent the whole URL, as in
  `POST https://host/path HTTP/1.1`. A forward proxy that requests go through in
  plain HTTP needs the URL: ask for it with `khc_enable_absolute_target()`, on
  the `khc_t` given to kii or tio.

jkii:

- An integer's type follows its value: `int32_t`, then `int64_t`, then overflow
  or underflow, whatever its length. 1.x went by the number of characters, so
  `2147483648` could be an overflow, and very long integers were doubles.
- A field `jkii_parse()` is asked for as a double takes a number of any form:
  a whole one without a fraction, as `25`, is read as 25.0, as
  `jkii_member_double()` reads it. 1.x reported a type mismatch for an integer,
  unless it was a very long one.
- Integers with leading zeros are invalid, path indices such as `/[010]`
  included. 1.x read them as octal. `0` and `-0` are still numbers.
- Numbers without digits, such as `-`, `1e` and `1e+`, are invalid.
- Only `null`, `true` and `false` in full are those values. 1.x took a prefix of
  one, such as `n` or `t`, for it.
- Empty or whitespace-only input is `JKII_ERR_INVALID_INPUT`.
- The whole string is checked to be JSON, as ECMA-404 has it, before anything
  is looked up, and anything else is `JKII_ERR_INVALID_INPUT`: an unquoted or
  non-string key, as in `{x:1}`; a missing or stray comma or colon, as in
  `{"a":1,}` or `{"a"{"b":1}}`; a key without a value, as in `{"a"}`; a control
  character or a bad escape in a string; text after the root object or array.
  So is nesting objects and arrays deeper than 32 levels. 1.x, with jsmn's
  lenient grammar, took them all, `{x:1}` for an object whose key no lookup
  found and the key before a missing colon for the parent of what followed.
- When `jkii_parse()` returns `JKII_ERR_INVALID_INPUT`, it sets each field's
  `result` to `JKII_FIELD_ERR_NOT_FOUND`. It used to leave them as the caller
  had them, so that a field zeroed before the call read `JKII_FIELD_ERR_OK`, as
  if it had been found.
- Fields looked up by name are found only in an object. In an array, 1.x took
  the elements for pairs of a name and a value. Fields looked up by path still
  reach an array's elements.
- A path lookup doesn't find a key that isn't a string, or follow a path that
  isn't valid.
- `jkii_parse()` never writes a number or a boolean into a field that has a
  buffer, one whose `field_copy_buff_size` isn't 0: `field_copy` holds the
  buffer's address then, and a number written over it would be where the next
  document's string is copied to, for a field used again. Such a field
  expected as `JKII_FIELD_TYPE_ANY` gets a number's or a boolean's type and
  position without its value, and one expected as a number or a boolean is
  `JKII_FIELD_ERR_COPY`. Leave `field_copy_buff_size` 0 for a field read as a
  number or a boolean, as a field zeroed before it is set has it.
- `jkii_escape_str()` can write six bytes for each one it reads, up from two. It
  returns -1 if the buffer is too small, so size one for it at
  `strlen(str) * 6 + 1`.

### If you start using sessions

`kii_session_t` is new and optional. Without one, tokens are handled as in 1.x.
With one:

- A `TIO_CB_SIZE` callback has to restart its `TIO_CB_READ` reader whenever it is
  called, as the updater uploads again after a token is renewed.
- A renewal keeps a copy of `khc_t` on the stack of the task making the request,
  about 700 bytes on x86-64. Allow for it in that task's stack.
- A renewal for a request whose body was built in the buffer set by
  `kii_set_buff()` takes the room after the body, so that the request can be
  sent again: `KII_SESSION_RENEW_BUFF_SIZE` at most, 1152 bytes as kii is built
  by default. Where the body leaves less, as a 1024-byte buffer always does for
  tio, it takes the buffer set by `kii_session_set_renew_buff()`, or allocates
  one with `malloc()` for as long as it lasts. An application that keeps ebisu
  off the heap sets that buffer too. A renewal that can have neither fails the
  request with `KII_ERR_ALLOCATION`, or `TIO_ERR_ALLOCATION` from tio, the
  token not renewed.
- A push task whose `kii_t` didn't onboard, such as one given a saved author
  with `kii_session_set_author()`, gets its MQTT endpoint by onboarding again
  when the session renews tokens so and has the thing's password, which tio's
  sessions do once `kii_session_set_password()` is called. The token is renewed
  too, and `KII_CB_AUTHOR_UPDATED` called. Without the password, the task
  installs push and fetches the endpoint, as without a session.
