# tio {#tio_readme}

With `tio` and Kii Interaction Framework, you can quickly implement IoT devices
which supports following functionalities.

- Read data from sensors and upload data to cloud periodically.
- Receive remote control command from cloud and process it in your IoT device application.

`tio` consists of following modules.

- `tio_handler_t`

Responsible for watching remote control command and propagate the command to
IoT device application.

Once the module has been started,
The loop inside the module keeps watching command arrival from the cloud.

- `tio_updater_t`

Responsible for upload data read from sensors equipped to IoT devices.

Once the module has been started,
The loop inside the module keeps asking for update by sensors periodically with the specified interval.

You can choose to run both `tio_handler_t` and `tio_updater_t` or either one.

# Samples

Each sample is a thing that onboards, uploads its state periodically and
handles the commands it receives, with tio on one platform. Most give tio
platform's ports for their system, sockets and TLS; the esp32 sample has
callbacks of its own.

| Sample | Target | Built with | System, sockets and TLS | What CI does |
|---|---|---|---|---|
| [linux](https://github.com/KiiPlatform/ebisu/blob/master/tio/linux-sample/README.md) | Linux | CMake | platform's POSIX and OpenSSL ports | builds it for 32-bit ARM and on musl, and analyses it with clang-tidy and GCC's `-fanalyzer`; doesn't run it |
| [win32](https://github.com/KiiPlatform/ebisu/blob/master/tio/win32-sample/README.md) | Windows | CMake, with mingw-w64 or MSVC | platform's Win32 and Schannel ports | builds it with mingw-w64 and with MSVC; doesn't run it |
| [freertos](https://github.com/KiiPlatform/ebisu/blob/master/tio/freertos-sample/README.md) | the MPS2 AN385 board QEMU emulates, a Cortex-M3 | CMake, with the Arm GNU toolchain | platform's FreeRTOS, FreeRTOS-Plus-TCP and mbedTLS ports | runs it in QEMU: built with its clock's floor in 2040, it has to refuse the server's certificate as expired, and with the secrets it runs against Kii Cloud |
| [esp32](https://github.com/KiiPlatform/ebisu/blob/master/tio/esp32-sample/README.md) | ESP32, on a board over Wi-Fi, or in Espressif's QEMU | ESP-IDF 5.5 or 6.1, with ebisu's ESP-IDF component | platform's FreeRTOS, lwIP and mbedTLS ports, over ESP-IDF's | builds it for both with ESP-IDF 5.5 and with 6.1, and runs it in Espressif's QEMU with each, as for the freertos sample |
| [zephyr](https://github.com/KiiPlatform/ebisu/blob/master/tio/zephyr-sample/README.md) | the `qemu_x86` board, in QEMU, or a board of Zephyr's | Zephyr 3.7 or later, with west and ebisu's Zephyr module | platform's Zephyr port, its HTTP and MQTT clients, over Zephyr's TLS sockets, HTTP client and MQTT library | builds it with Zephyr 3.7, 4.2, 4.3 and 4.5, and runs it in QEMU with each, as for the freertos sample, the certificate refused from 4.2 on, and with 3.7 every connection without a time of day |
| [amebaz2](https://github.com/KiiPlatform/ebisu/blob/master/tio/amebaz2-sample/README.md) | Realtek's AmebaZ2, the RTL8710C | its SDK, ameba-rtos-z2 | platform's FreeRTOS, lwIP and mbedTLS ports, over the SDK's FreeRTOS V10.0.1, lwIP 2.0.2 and mbedTLS 2.4.0 | builds the firmware image, which nothing runs, and runs the large tests on the SDK's FreeRTOS, lwIP and mbedTLS in QEMU |
| [amebaz](https://github.com/KiiPlatform/ebisu/blob/master/tio/amebaz-sample/README.md) | Realtek's AmebaZ, the RTL8710B and RTL8711B | its SDK, ameba-rtos-1 | platform's FreeRTOS, lwIP, and mbedTLS or PolarSSL (experimental) ports, over the SDK's FreeRTOS V8.1.2, lwIP 1.4.1, and mbedTLS 2.4.0 or PolarSSL 1.3.8 | builds the firmware's images with each library, which nothing runs, and runs the large tests on the SDK's FreeRTOS, lwIP, and each library, in QEMU |

Two older samples, for TI's CC3200 and for the GT202 Wi-Fi module, are in
[legacy](https://github.com/KiiPlatform/ebisu/blob/master/legacy/README.md):
they connect without TLS, or with TLS that accepts any server, and nothing
builds or runs them.

# Use `tio_handler_t`

## Callback functions

Application developer needs to prepare following callback functions.

<a name="task-callbacks"></a>
### The system

`tio_handler_t` needs executing task asynchronously since it keeps waiting for commands sent to MQTT topic,
and both it and `tio_updater_t` need to wait between attempts. The way of doing both varies in different
environments, so the application gives `tio` an `ebisu_system_t`, from
[core](https://github.com/KiiPlatform/ebisu/blob/master/core/README.md).

It is a struct holding a pointer to a table of operations, which `tio` calls with the system itself as their
first argument:

```c
typedef struct ebisu_system_ops_t {
    ebisu_task_code_t (*task_create)(ebisu_system_t* self, const char* name,
            EBISU_TASK_ENTRY entry, void* entry_param);
    void (*delay_ms)(ebisu_system_t* self, uint32_t msec);
    uint64_t (*monotonic_ms)(ebisu_system_t* self);
} ebisu_system_ops_t;
```

- `task_create` runs `entry(entry_param)` in a task of its own.
- `delay_ms` waits. `usleep(msec * 1000)` would overflow above about 71 minutes, and return early on a signal.
- `monotonic_ms` gives milliseconds since any fixed origin. It never goes back, and does not jump when the wall
  clock is set. A 32-bit tick counter has to be extended to 64 bits, or it wraps after about 49.7 days.

Typical implementation with `pthread`, as in
[platform's POSIX port](https://github.com/KiiPlatform/ebisu/blob/master/platform/posix/src/ebisu_posix.c), which an application on Linux or macOS can link as it is,
with `ebisu_posix_system()`. A system with no
state of its own can be one static object for everything:

```c
static ebisu_task_code_t task_create(ebisu_system_t* self, const char* name,
        EBISU_TASK_ENTRY entry, void* param)
{
    pthread_t pthid;
    if (pthread_create(&pthid, NULL, entry, param) != 0) {
        return EBISU_TASK_FAIL;
    }
    /* Nothing joins a task, so its thread has to go by itself when it ends. */
    pthread_detach(pthid);
    return EBISU_TASK_OK;
}

static void delay_ms(ebisu_system_t* self, uint32_t msec)
{
    struct timespec left;
    left.tv_sec = msec / 1000;
    left.tv_nsec = (long)(msec % 1000) * 1000000;
    while (nanosleep(&left, &left) == -1 && errno == EINTR) {
    }
}

static uint64_t monotonic_ms(ebisu_system_t* self)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000;
}

static const ebisu_system_ops_t linux_system_ops = { task_create, delay_ms, monotonic_ms };
static ebisu_system_t system_ = { &linux_system_ops };

ebisu_system_t* linux_system(void)
{
    return &system_;
}
```

A system that needs state, such as a stack size for its tasks, embeds `ebisu_system_t` in a struct of its own and
gets that back from `self` with `EBISU_CONTAINER_OF()`, as sockets do below.

### Task continue callback

Task continue callback is used to determine whether to continue or exit task from the loop.

Task continue callback signature:

```c
typedef bool (*KII_CB_TASK_CONTINUE)(void* task_info, void* userdata);
```

Implementation in example app:

```c
bool _handler_continue(void* task_info, void* userdata) {
    if (term_flag) {
        return false;
    } else {
        return true;
    }
}
```

`term_flag` is a variable determines whether to continue.
Example app set it true when received `SIGINT` generated by Ctrl-C.

Note that we use `atomic_bool` type introduced in C11 since `term_flag` is referenced from signal handler, main thread and handler task thread (`_handler_continue()` is executed in handler task thread.)

### Task exit callback

Task exit callback is called when task continue callback returns `false`
or unrecoverable error occurs.

In this callback, you may need to free memories used for the handler task and other necessary steps when exiting task.
The task has closed its MQTT connection by then, so don't close it here. The callback may call `tio_handler_start()` to start the task again.

Stop the task through the continue callback. A task ended any other way, such as by killing its thread, needs `tio_handler_init()` before starting again, as `tio_handler_start()` refuses while it counts as running. The same goes for `tio_updater_t`.

In the example app, we don't give allocated memory to `tio_handler` and `pthread` doesn't requires special treatment when exit loop, just set flag that indicate
task has been exited safely.

```c
void _handler_exit(void* task_info, void* userdata) {
    printf("_handler_exit called\n");
    handler_terminated = true;
}
```

`handler_terminated` is a variable indicates that resources allocated by handler is now all freed.

Details of memory management when exiting handler task, please refer to API reference of `tio_handler_set_cb_task_exit()`.

We use `atomic_bool` here since the flag is referenced in main thread as well before exiting the process. (`_handler_exit()` is executed in handler task thread.)

### Sockets

`tio` provides abstraction of socket related functions. Each connection is an `ebisu_socket_t`: a pointer to a table
of operations, which `tio` calls with the socket itself as their first argument.

```c
typedef struct ebisu_socket_ops_t {
    ebisu_sock_code_t (*connect)(ebisu_socket_t* self, const char* host, uint16_t port);
    ebisu_sock_code_t (*send)(ebisu_socket_t* self, const char* buffer, size_t length,
            size_t* out_sent_length);
    ebisu_sock_code_t (*recv)(ebisu_socket_t* self, char* buffer, size_t length_to_read,
            size_t* out_actual_length);
    ebisu_sock_code_t (*close)(ebisu_socket_t* self);
    bool (*recv_timed_out)(ebisu_socket_t* self);  /* Optional, MQTT only. */
    ebisu_sock_error_t (*last_error)(ebisu_socket_t* self, long* out_detail);  /* Optional. */
    bool (*recv_wait)(ebisu_socket_t* self, uint32_t timeout_ms);  /* Optional, not called by tio. */
} ebisu_socket_ops_t;
```

`last_error` says why the last operation that returned `EBISU_SOCK_FAIL` failed. From the error callback,
`tio_handler_get_sock_error()` gives it for the handler's HTTP socket, and `tio_updater_get_sock_error()` for the
updater's socket. `recv_wait` is for kii's MQTT task when it publishes, which `tio` doesn't have it do. Initialize a
table whole, so that the operations it leaves out are `NULL`.

An implementation embeds `ebisu_socket_t` in the struct holding the connection's state, and gets that back from
`self` with `EBISU_CONTAINER_OF()`:

```c
typedef struct {
    ebisu_socket_t base;
    SSL* ssl;
    int socket;
} socket_context_t;

ebisu_sock_code_t sock_cb_close(ebisu_socket_t* self)
{
    socket_context_t* ctx = EBISU_CONTAINER_OF(self, socket_context_t, base);
    ...
}
```

You can see implementation with OpenSSL at [platform's OpenSSL port](https://github.com/KiiPlatform/ebisu/blob/master/platform/openssl/src/ebisu_openssl.c),
which an application on Linux or macOS can link as it is, as the linux-sample does.

The [khc README](https://github.com/KiiPlatform/ebisu/blob/master/khc/README.md#writing-callbacks)
has what these operations have to do that `tio` can't check for them, such as timeouts and `SIGPIPE`.

Note that, `tio_handler` uses MQTT(s) to receive remote control commands and uses HTTP(s) to send the result of command execution,
so it takes two sockets: one for each. Both can have the same operations, but they must be different objects, as the two
connections are open at the same time. Please also check [Asynchronous task management](#asynchronous-task-management) section as well.

For both MQTT and HTTP, using them over secure connection is highly recommended.
Our cloud supports non-secure connection for now. However, we may terminate supports of insecure connections in the future.

<a name="mqtt-socket-notes"></a>
#### Notes about socket implementation used for MQTT.

The handler connects to the broker with an MQTT client, kmqtt's in the samples,
on the MQTT socket. That socket must be blocking mode, with a send timeout, and
its recv timeout must be the one given to `kmqtt_set_socket()`.

With a `monotonic_ms` in the system set by `kmqtt_set_system()`, kmqtt times
the keep-alive by it, and sends `PINGREQ` early enough that a receive running
into its timeout still ends within the keep-alive. Without one, it estimates
the time since the last MQTT message it sent from the recv timeout and its own
waits, which misses the time spent elsewhere, such as in the action callback.

The keep-alive interval, 300 seconds unless set, has to be longer than the recv
timeout, which then has to be above 0: kmqtt doesn't connect otherwise, and the
handler's task ends with `KII_MQTT_ERR_CLIENT`. It should be longer than the
send timeout too; a few minutes avoids congestion.

```c
    kmqtt_set_socket(mqtt, &mqtt_ssl_ctx->base, 15);
    tio_handler_set_keep_alive_interval(handler, 300);
```

When the recv timeout runs out with nothing received, the MQTT socket's recv
should return `EBISU_SOCK_FAIL`. `EBISU_SOCK_OK` with 0 bytes means the broker
closed the connection, and `tio_handler` connects again.

A lost connection makes recv return `EBISU_SOCK_FAIL` as well. To tell it from a
timeout, give the socket the optional `recv_timed_out` operation: it returns
`true` if the last receive timed out, and `false` if it failed otherwise, in
which case `tio_handler` connects again. Without it, every
`EBISU_SOCK_FAIL` while waiting for a command is taken for a timeout, and a lost
connection is only noticed when a `PINGREQ` fails or goes unanswered; with a
keep-alive interval of 0, never.
See `openssl_recv_timed_out()` in [platform's OpenSSL port](https://github.com/KiiPlatform/ebisu/blob/master/platform/openssl/src/ebisu_openssl.c).

<a name="action-callback"></a>
### Action callback

Action callback is called when the IoT device receives remote control command.
You can implement IoT device specific control in the callback such as turn on/ off devices or changes level of actuators, etc.

Action callback signature:

```c
typedef bool (*TIO_CB_ACTION)(
    tio_action_t* action,
    tio_action_err_t* err,
    tio_action_result_data_t* data,
    void* userdata);
```

- `tio_action_t.alias` is a string represents the alias of the trait which represents set of capabilities equipped.
  It is not null-terminated: its length is `tio_action_t.alias_length`.

eg.) "AirConditioner", "LevelMonitor", etc.

- `tio_action_t.action_name` is a string represents the name of action.
  It is not null-terminated: its length is `tio_action_t.action_name_length`.

eg.) "setPresetTemperature", "executeMonitering", etc.

- `tio_action_t.action_value` is a subject of the action.

eg.) If the `action_name` is "setPresetTemperature", `action_value.type` might be a `long_value` and it's value is 26, 18, etc.

When the execution is failed, you can set the message in `err` argument and returns false. The result of execution and error message is stored in the cloud.

When it succeeds, you can set data to store with the result in `data`, as a null-terminated JSON string of at most 127 bytes. It must be valid JSON, or the command's results are not sent.

`userdata` argument is a context object pointer given to `tio_handler_start()` method.

Alias, action name, action value and its type is defined by the feature called `Trait`.

For more details about Trait, please refer to the [document](http://docs.kii.com/en/guides/thingifsdk/).

## Set-up `tio_handler_t` instance

Here's the set-up code extracted from example app.
The full code can be checked [handler_init() in example.c](https://github.com/KiiPlatform/ebisu/blob/master/tio/linux-sample/example.c)

```c
    tio_handler_init(handler);

    tio_handler_set_app(handler, KII_APP_ID, KII_APP_HOST);

    tio_handler_set_system(handler, ebisu_posix_system());

    khc_init(http);
    khc_set_socket(http, &http_ssl_ctx->base);
    khc_set_system(http, ebisu_posix_system());
    tio_handler_set_http(handler, &http->base);
    /* kmqtt connects to the broker on its socket, with its receive timeout,
       and reads each message into its buffer. */
    kmqtt_init(mqtt);
    kmqtt_set_socket(mqtt, &mqtt_ssl_ctx->base, TO_RECV_SEC);
    kmqtt_set_buff(mqtt, mqtt_buffer, mqtt_buffer_size);
    kmqtt_set_system(mqtt, ebisu_posix_system());
    tio_handler_set_mqtt(handler, &mqtt->base);

    tio_handler_set_http_buff(handler, http_buffer, http_buffer_size);

    tio_handler_set_keep_alive_interval(handler, HANDLER_KEEP_ALIVE_SEC);

    tio_handler_set_cb_task_continue(handler, _handler_continue, NULL);
    tio_handler_set_cb_task_exit(handler, _handler_exit, NULL);
```

Here's anatomy of set-up calls.

### `tio_handler_init` call

This function must be called prior to any other functions of `tio_handler_t`.

### `tio_handler_set_app` call

Set the Kii application information.

In the example, `KII_APP_ID` and `KII_APP_HOST` is defined as Macro.
Those are used to identify work space in the cloud and the value is determined when you Kii Cloud App has been created.
To create your Kii Cloud App, Sign-up to [Developer console](https://developer.kii.com).

### Set-up the system, the HTTP client and the MQTT client

```c
    tio_handler_set_system(handler, ebisu_posix_system());
```

The handler's requests go through an HTTP client, an `ebisu_http_t` as core's
`ebisu_http.h` describes: khc's here, the `base` of a `khc_t`, which sends them
on `http_ssl_ctx`, waiting with the system's delay for a socket that isn't
ready. What is khc's own, its socket, system, logger and buffers, is set on
it. The handler's MQTT connection goes through an MQTT client, an
`ebisu_mqtt_t` as core's `ebisu_mqtt.h` describes: kmqtt's here, the `base` of
a `kmqtt_t`, on a socket of its own, `mqtt_ssl_ctx`, since the connection and
its life-cycle are different. What is kmqtt's own, its socket with its receive
timeout, buffer, system and logger, is set on it. The handler and the updater
each need an HTTP client of their own.
`tio` keeps a pointer to each object, so they have to outlive the handler's task. If your application allocates memory/ resources for them,
application is responsible to free those memory/ resources.

```c
    khc_init(http);
    khc_set_socket(http, &http_ssl_ctx->base);
    khc_set_system(http, ebisu_posix_system());
    tio_handler_set_http(handler, &http->base);
    kmqtt_init(mqtt);
    kmqtt_set_socket(mqtt, &mqtt_ssl_ctx->base, TO_RECV_SEC);
    kmqtt_set_system(mqtt, ebisu_posix_system());
    tio_handler_set_mqtt(handler, &mqtt->base);
```

The site is reached on the scheme's port, 443, or 80 with
`tio_handler_enable_insecure_http()`, unless `tio_handler_set_http_port()`
sets another.

### Set-up buffers

`tio_handler` needs memory buffer to store HTTP/ MQTT payloads.

In this example, assigned 4KB for HTTP payloads and 2KB for MQTT payloads.
This size may covers most use-cases.
However, If you're remote command definition is more and larger, you may need to allocate larger size.

Note that buffer for HTTP and MQTT must be isolated. Passing overlapping memory causes undefined behavior.

```c
    tio_handler_set_http_buff(handler, http_buffer, http_buffer_size);
    kmqtt_set_buff(mqtt, mqtt_buffer, mqtt_buffer_size);
```

Each HTTP request also takes from the heap, unless they are set, khc's buffer
for what it sends and receives, of 1024 bytes, and its buffer for a response
header, of 256, and tio's for the request's headers, of
`KII_REQ_HEADER_BUFF_SIZE`. The [FreeRTOS](freertos-sample/main.c) and
[ESP32](esp32-sample/main/app_main.c) samples set all three, so that ebisu
takes nothing from the heap:

```c
    khc_set_stream_buff(http, stream_buff, sizeof(stream_buff));
    khc_set_resp_header_buff(http, resp_header_buff, sizeof(resp_header_buff));
    tio_handler_set_req_header_buff(handler, req_header_buff, sizeof(req_header_buff));
```

1024 bytes are enough for the headers, a renewal's of the token included. The
updater has the same setter, and its khc the same, and needs buffers of its
own.

### Set-up MQTT socket timeout.

kmqtt needs the socket's receive timeout in seconds to send MQTT `PINGREQ`
periodically, which `kmqtt_set_socket()` gives it with the socket, as above.

Note that application must implement socket timeout in the socket implementation.
You can see example [here](https://github.com/KiiPlatform/ebisu/blob/master/platform/openssl/src/ebisu_openssl.c)

### Set-up MQTT Keep Alive interval.

In the example, `HANDLER_KEEP_ALIVE_SEC` is defined as Macro and value is 300 (in seconds).

MQTT have mechanism called `Keep Alive` detecting stale connection between the MQTT broker.

`tio_handler_t` acts as MQTT clients and send `PINGREQ` to MQTT broker periodically with the specified interval.
If `PINGRESP` from MQTT broker is not present, `tio_handler_t` would close the current connection and make fresh connection again.

If interval is set to 0, `Keep Alive` is turned off and no `PINGREQ` message is send to MQTT broker.

We highly recommend setting Keep Alive interval greater than 0 to detect disconnection.
Recommended interval is few minutes since too small interval may cause network congestion and increases cloud cost.

MQTT keep alive interval must be larger than recv/ send timeout.

```c
    tio_handler_set_keep_alive_interval(handler, HANDLER_KEEP_ALIVE_SEC);
```

<a name="session"></a>
## Set up a session

Access tokens expire. A `kii_session_t` holds the thing's token and, whenever
the server refuses it, renews it the way it was obtained: by onboarding again
through Thing-IF, with the thing's vendor thing ID and password. It then sends
the refused request again. When the MQTT broker refuses the handler's
credentials, the handler gets new ones the same way, as onboarding returns the
MQTT endpoint along with the token. tio thus talks only to Thing-IF and the
MQTT broker.

The `tio_handler_t` and the `tio_updater_t` of a device share one session, so
that a token refused to either is renewed once, for both.

A command's results refused for the token are sent again once it is renewed.
The renewal takes the room the results leave in the handler's HTTP buffer, or,
where that is less than `KII_SESSION_RENEW_BUFF_SIZE`, 1152 bytes, one from the
heap for as long as it lasts, unless the session has one of its own. A device
that keeps ebisu off the heap gives it one:

```c
    static char renew_buff[KII_SESSION_RENEW_BUFF_SIZE];
    kii_session_set_renew_buff(&session, renew_buff, sizeof(renew_buff));
```

Here's the set-up code extracted from [example.c](https://github.com/KiiPlatform/ebisu/blob/master/tio/linux-sample/example.c).

```c
    kii_session_t session;
    kii_session_init(&session);
    kii_session_set_lock(&session, &session_lock.base);
    kii_session_set_system(&session, ebisu_posix_system());
    kii_session_set_cb_author_updated(&session, author_updated_callback, NULL);
    if (tio_handler_set_session(&handler, &session) != TIO_ERR_OK ||
            tio_updater_set_session(&updater, &session) != TIO_ERR_OK) {
        printf("failed to set the session.\n");
        exit(1);
    }
    // Used to onboard again when the server refuses the token, or the broker
    // the MQTT credentials.
    kii_session_set_password(&session, vendorThingID, password);
```

Set the session before [onboarding](#execute-onboarding), which then stores the
token it obtains in the session. The samples onboard at each start. To use a
token saved before a restart instead, give it to the session with
`kii_session_set_author()`. The handler then gets its MQTT endpoint by
onboarding again with the session's password, which renews the token too, and
without the password from Kii Cloud's API, installing push first, as without
onboarding.

Once the server refuses the password, the session doesn't try it again for 5
minutes, then twice as long after each further refusal, up to an hour:
where the application limits login attempts, trying a wrong password whenever
a token is refused would soon lock the thing out. Meanwhile requests refused for
their token fail. Calling `kii_session_set_password()` again ends the wait.

### Lock

Required. The handler's MQTT task and the updater's task both use the session,
and the lock keeps one of them from renewing the token while the other does. It
is held for the length of the renewal request. It need not be recursive. On a
platform where the two tasks cannot run at the same time, its operations can do
nothing.

An `ebisu_lock_t` is a pointer to its operations, embedded in the struct holding
the mutex:

```c
typedef struct {
    ebisu_lock_t base;
    pthread_mutex_t mutex;
} linux_lock_t;

static void lock(ebisu_lock_t* self)
{
    pthread_mutex_lock(&EBISU_CONTAINER_OF(self, linux_lock_t, base)->mutex);
}

static void unlock(ebisu_lock_t* self)
{
    pthread_mutex_unlock(&EBISU_CONTAINER_OF(self, linux_lock_t, base)->mutex);
}

static const ebisu_lock_ops_t linux_lock_ops = { lock, unlock };
```

[platform's POSIX port](https://github.com/KiiPlatform/ebisu/blob/master/platform/posix/src/ebisu_posix.c) has this
one, `ebisu_posix_lock_t`, initialized with `ebisu_posix_lock_init()`.

### The system's monotonic clock

Required. The session times the expiry of tokens that have a lifetime, which
those onboarding issues do not, with the `monotonic_ms` of the
[system](#task-callbacks) set by `kii_session_set_system()`. It is called only
with the session lock held, so it can count the wraps of a 32-bit tick counter
without a lock of its own.

### Author updated callback

Called whenever the session's token changes: after onboarding and after every
renewal. A device that keeps its token across a restart saves the author here;
onboarding again leaves earlier tokens valid, so one that onboards at each
start, as the samples do, need not. It is called with the session lock held and
must not call `tio` or `kii` APIs.

```c
void author_updated_callback(const kii_author_t* author, void* userdata)
{
    save_author(author);
}
```

<a name="clock"></a>
## Keep the time

A device without a real-time clock needs the time to check the server's
certificate in its socket callbacks. The handler and the updater give an
`ebisu_server_clock_t` the time each response states, with
`tio_handler_set_clock()` and `tio_updater_set_clock()`. They run in tasks of
their own, so a clock they share needs a lock, set by
`ebisu_server_clock_set_lock()`. That has to be a lock of its own, not the
session's. A device whose system keeps the time sets `ebisu_system_clock()` on
its sockets instead, and needs neither. The [kii README](https://github.com/KiiPlatform/ebisu/blob/master/kii/README.md#the-time) describes the
clock and how the socket callbacks use it.

<a name="execute-onboarding"></a>
## Execute onboarding

For the first time, Step called `onboarding` is required.
In this step, Identifier of IoT device (thing ID) is generated and stored in cloud.

After the step, thing ID and access token is returned to IoT device.
By using thing ID and access token, cloud can identify the device when the remote command is sent to the device with the thing ID or sensor data sent from the device with the token.

This step can be skipped once thing ID and access token is stored by the IoT devices.

Alternatively, you can execute this step outside of the IoT Device and pass thing ID and access token to IoT devices. Typical example is using Mobile apps to execute the onboarding step and passing thing ID and access token to the devices via BLE, etc.

```c
    tio_code_t result = tio_handler_onboard(
            &handler,
            vendorThingID,
            password,
            thingType,
            firmWareVersion,
            layoutPosition,
            properties);
    tio_author_t author;
    tio_handler_copy_author(&handler, &author);
    /* thing ID and access token is stored in tio_author_t.
    printf("thing ID: %s\n", author.author_id);
    */
```

## Start module

Now, it's ready to start `tio_handler_t` module.

```c
    tio_handler_start(&handler, NULL, tio_action_handler, NULL);
```

- `author` is taken from the [session](#session) when one is set, and may be
  NULL. Without a session, pass the thing ID and access token obtained in the
  step of [Onboarding](#execute-onboarding), from `tio_handler_copy_author()`.

- `tio_action_handler` is the callback function pointer explained in [Action callback](#action-callback)

- last argument is context object pointer can be referenced in action callback.
  Passing NULL since we don't use context object in this example.

This call results to execute asynchronous tasks created by [Task callbacks](#task-callbacks).
The name of the task initiated by this call is exported as macro `KII_TASK_NAME_MQTT` defined in `kii.h`.

# Use `tio_updater_t`

## Callback functions

### The system, task callbacks, sockets

Similar to `tio_handler_t`.

`tio_updater_t` only uses HTTP(s) and does not use MQTT(s), so it takes one socket.

### State read callbacks

`tio_updater_t` uploads the IoT device state such as sensor readings periodically with the specified interval.

When the specified interval elapsed, `tio_updater_t` execute callback function to read the latest state of the IoT device.

Application can implement the process reading values from sensors, etc.

<a name="size-callback"></a>
#### Size callback.

Size callback is called to ask the size of new IoT device state.
This callback is called before the read callback.
If the returned size is 0, `tio_updater_t` skips updating device state.

With a [session](#session), it is called again when the server refused an upload
for its token and the session renewed it: the upload is then made again, and the
state read again from its beginning. The read callback must start over whenever
this callback is called.

Signature of size callback:

```c
typedef size_t (*TIO_CB_SIZE)(void* userdata);
```

`userdata` is context object pointer given to `tio_updater_start()` argument.

<a name="read-callback"></a>
#### Read callback

Read callback is used to read actual IoT device state.
Callback is repeatedly called until it returns 0.

```c
typedef size_t (*TIO_CB_READ)(
    char *buffer,
    size_t size,
    void *userdata);
```

- `buffer` : Callback implementation writes the state data to this buffer.

- `size` : Size of the buffer. Return how many bytes were written, which can be fewer than `size`, and 0 once the whole state has been read.

- `userdata` : Context object pointer passed to `tio_updater_start()` function.

Expected format of the IoT device state is defined by `Trait`.

eg.)

```json
{
    "AirConditionerAlias" : {
        "temperature" : 29,
        "presetTemperature" : 20
    }
}
```

- `AirConditionerAlias` is the name of the `Alias`.

- `temperature` is number type property defined in the `Trait`.

- `presetTemperature` is number type property defined in the `Trait`.

For more details about format of the IoT device state and `Trait`,
Please refer to (http://docs.kii.com/en/guides/thingifsdk/).

## Set-up `tio_updater_t` instance

Here's the set-up code extracted from example app.
The full code can be checked [updater_init() in example.c](https://github.com/KiiPlatform/ebisu/blob/master/tio/linux-sample/example.c)

```c
    tio_updater_init(updater);

    tio_updater_set_app(updater, KII_APP_ID, KII_APP_HOST);

    tio_updater_set_system(updater, ebisu_posix_system());

    tio_updater_set_http_buff(updater, buffer, buffer_size);

    khc_init(http);
    khc_set_socket(http, &sock_ssl_ctx->base);
    khc_set_system(http, ebisu_posix_system());
    tio_updater_set_http(updater, &http->base);

    tio_updater_set_interval(updater, UPDATE_PERIOD_SEC);

    tio_updater_set_cb_task_continue(updater, _updater_continue, NULL);
    tio_updater_set_cb_task_exit(updater, _updater_exit, NULL);
```

- `tio_updater_set_interval()` specifies interval of uploading state in seconds.

Other set-up process is similar to `tio_handler_t`.

## Execute onboarding

`tio_updater_onboard()` method is similar to `tio_handler_onboard()`.

If you use both `tio_handler_t` and `tio_updater_t` for an IoT device, you just need to execute onboarding process from either one. No need to execute onboarding for both method since the thing ID bonding process just need to be executed once.

After the onboarding has been done, you can get `tio_author_t` instance from either `tio_handler_t` or `tio_updater_t` and pass it to `tio_handler_start()` or `tio_updater_start()` method.
With a [session](#session) shared by both, they take the author from it instead.

## Start module

Now, it's ready to start the updater module.

Here's code extracted from [example app](https://github.com/KiiPlatform/ebisu/blob/master/tio/linux-sample/example.c).

```c
    tio_updater_start(
        &updater,
        author,
        updater_cb_state_size,
        &updater_file_ctx,
        updater_cb_read,
        &updater_file_ctx);
```

- `author` : Pointer to `tio_author_t` instance obtained from onboarded `tio_handler_t`, or NULL when a [session](#session) is set.

- `updater_cb_state_size` : [Size callback](#size-callback) function pointer.

- `updater_cb_read` : [Read callback](#read-callback) function pointer.

- `updater_file_ctx` : Context object pointer referenced from both size callback/ read callback.

<a name="asynchronous-task-management"></a>
# Asynchronous task management

`tio` execute multiple asynchronous tasks.

The name of tasks executed by `tio_handler_t` and `tio_updater_t` listed bellow.

## Tasks executed by `tio_handler_t`.

- `KII_TASK_NAME_MQTT` is a name of the task defined at `kii.h` and passed as argument when `task_create` of the system set by `tio_handler_set_system()` is called to create task/ thread.

    The task creation is requested once when the `tio_handler_start()` method is invoked.

    This task is responsible for connecting to MQTT with the endpoint onboarding returned, receiving messages from MQTT and propagating them to the app by the `TIO_CB_ACTION` callback, and sending MQTT `PINGREQ` periodically. If the handler was started without onboarding, or the broker refuses the credentials, it gets the MQTT endpoint by onboarding again with the [session](#session)'s password, or without one through the REST API.

    This task calls the operations of the objects, and the callbacks, set by following APIs.

    - `tio_handler_set_http()`, the HTTP client and what it calls, such as khc's socket
    - `tio_handler_set_mqtt()`, the MQTT client and what it calls, such as kmqtt's socket
        (Its `recv_timed_out` is optional. See [Notes about socket implementation used for MQTT](#mqtt-socket-notes).)
    - `tio_handler_set_system()` (`delay_ms`)
    - `tio_handler_start()` (`TIO_CB_ACTION` callback)
    - `tio_handler_set_cb_err()`
        (Optional. In case set the error handler for debugging, etc.)
    - `tio_handler_set_logger()`
        (Optional. The logger its MQTT task's events and the steps of a command that fail are logged to. khc logs the requests to the logger set by `khc_set_logger()`, and kmqtt the MQTT packets to the one set by `kmqtt_set_logger()`.)

    This task uses buffers set by following APIs.

    - `tio_handler_set_http_buff()`
    - `kmqtt_set_buff()`, on the MQTT client

    Those two buffers must be separated and have no overlaps.

## Tasks executed by `tio_updater_t`.

- `TIO_TASK_NAME_UPDATE_STATE` is a name of the task declared in `tio.h` and passed as argument when `task_create` of the system set by `tio_updater_set_system()` is called to create task/ thread.

    The task creation is requested once when the `tio_updater_start()` method is invoked.

    This task is responsible for periodically updates the IoT device state with the specified interval.

    This task calls the operations of the objects, and the callbacks, set by following APIs.

    - `tio_updater_set_http()`, the HTTP client and what it calls, such as khc's socket
    - `tio_updater_set_system()` (`delay_ms`)
    - `tio_updater_start()` (`TIO_CB_SIZE`, `TIO_CB_READ` callbacks.)
    - `tio_updater_set_cb_err()`
        (Optional. In case set the error handler for debugging, etc.)
    - `tio_updater_set_logger()`
        (Optional. The logger a state the updater couldn't upload is logged to. khc logs the requests to the logger set by `khc_set_logger()`.)

    This task uses buffers set by following APIs.

    - `tio_updater_set_http_buff()`

## Handling a command later

A command whose actions take long, moving a motor or writing a firmware, keeps
the handler's task from the MQTT connection for as long: it answers no ping
meanwhile. Such a command can be taken in the push callback, set by
`tio_handler_set_cb_push()`, handled on a task of the application's, and
answered from there with `tio_handler_handle_command()`. Two things are the
application's to do:

- **Copy the command in the push callback.** It is given in the handler's MQTT
  buffer, which the next packet overwrites, so it is the command only until the
  callback returns. It has no terminating NUL.
- **Set a lock with `tio_handler_set_http_lock()`,** before starting the
  handler. `tio_handler_handle_command()` sends the results with the
  handler's HTTP socket and buffers, which the handler's task uses too, for
  the next command and to get the MQTT endpoint again. Each holds the lock
  while it does, so one waits for the other: without it nothing keeps the two
  apart, and `tio_handler_handle_command()` is for the handler's own task
  alone.

```c
/* At set-up, before tio_handler_start(): tio_handler_set_http_lock(&handler,
   &http_lock.base), an ebisu_lock_t as the session's. */
static char pending[1024];
static size_t pending_length;

static bool push_cb(const char* message, size_t message_length, void* userdata)
{
    if (message_length > sizeof(pending)) {
        return false; /* No room to keep it: handled now, on the handler's task. */
    }
    memcpy(pending, message, message_length);
    pending_length = message_length;
    wake_worker();
    return true; /* The application's to handle. */
}

/* On the application's task, when the work is done. */
static void worker_answers(void)
{
    tio_handler_handle_command(&handler, pending, pending_length, action_cb, NULL);
}
```

A message that isn't a command reaches the push callback too: one the
application doesn't recognize it returns `false` for, and the handler ignores
what isn't a command.

## Avoiding race condition

- Above 2 tasks `KII_TASK_NAME_MQTT` and `TIO_TASK_NAME_UPDATE_STATE` would be executed in parallel. Therefore, if the callback implementation shares the resource that need exclusive access, you need to implement access control mechanism.

- Both tasks call the callbacks of a [session](#session) they share. Its lock guards the session itself.

- You must prepare independent buffers which does not have overlaps.
