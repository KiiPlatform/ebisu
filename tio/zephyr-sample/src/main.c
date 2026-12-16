#include <stdio.h>
#include <string.h>

#include <tio.h>
#include <ebisu_server_clock.h>
#include <ebisu_zephyr.h>
#include <ebisu_zephyr_http.h>
#include <ebisu_zephyr_mqtt.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#if defined(CONFIG_EBISU_SAMPLE_SNTP)
#include <zephyr/net/sntp.h>
#include <zephyr/net/socket.h>
#include <zephyr/posix/time.h>
#endif

LOG_MODULE_REGISTER(ebisu_sample, LOG_LEVEL_INF);

#define HANDLER_HTTP_BUFF_SIZE 4096
#define HANDLER_KEEP_ALIVE_SEC 300
#define UPDATER_HTTP_BUFF_SIZE 4096
/* What Zephyr's HTTP client reads a response into, and each of its headers is
   put together in. */
#define HTTP_RECV_BUFF_SIZE 1024
#define RESP_HEADER_BUFF_SIZE 256
/* A request's headers, and a renewal's of the token after them: under 500
   bytes with an app ID of 8 characters and tokens of 43, under 900 with the
   longest kii keeps. */
#define REQ_HEADER_BUFF_SIZE 1024
/* The MQTT library's: a packet but for a message's payload, and the longest
   CONNECT, with the thing's MQTT credentials. And a message received, its
   topic and payload. */
#define MQTT_RX_BUFF_SIZE 512
#define MQTT_TX_BUFF_SIZE 1024
#define MQTT_MESSAGE_BUFF_SIZE 2048

#define TO_RECV_SEC 15
#define TO_SEND_SEC 15
#define TO_CONNECT_SEC 15

/* ebisu's tasks: preemptible, below the network stack's threads. */
#define TASK_PRIORITY 8

/* The CA certificates the server's certificate has to chain to, PEM, which
   mbedTLS takes with a NUL after it: see CMakeLists.txt. */
static const unsigned char ca_pem[] = {
#include "ca.pem.inc"
    0x00
};

/* Large, so not on main's stack. The handler and the updater run in tasks of
   their own, so each has its own. */
static char handler_http_buff[HANDLER_HTTP_BUFF_SIZE];
static char handler_recv_buff[HTTP_RECV_BUFF_SIZE];
static char handler_resp_header_buff[RESP_HEADER_BUFF_SIZE];
static char handler_req_header_buff[REQ_HEADER_BUFF_SIZE];
static uint8_t handler_mqtt_rx[MQTT_RX_BUFF_SIZE];
static uint8_t handler_mqtt_tx[MQTT_TX_BUFF_SIZE];
static char handler_mqtt_message[MQTT_MESSAGE_BUFF_SIZE];
static char updater_http_buff[UPDATER_HTTP_BUFF_SIZE];
static char updater_recv_buff[HTTP_RECV_BUFF_SIZE];
static char updater_resp_header_buff[RESP_HEADER_BUFF_SIZE];
static char updater_req_header_buff[REQ_HEADER_BUFF_SIZE];

static tio_handler_t handler;
static tio_updater_t updater;
/* Their HTTP clients, Zephyr's, and the handler's MQTT client, Zephyr's MQTT
   library. */
static ebisu_zephyr_http_t handler_http;
static ebisu_zephyr_mqtt_t handler_mqtt;
static ebisu_zephyr_http_t updater_http;
static kii_session_t session;
/* ebisu's Zephyr port: the tasks it makes have CONFIG_EBISU_SAMPLE_TASK_STACK_SIZE
   bytes of stack. */
static ebisu_zephyr_system_t sample_system;
static ebisu_server_clock_t device_clock;
static ebisu_zephyr_lock_t clock_lock;
static ebisu_zephyr_lock_t session_lock;
/* The connections' TLS, Zephyr's TLS sockets, of the CA certificates. */
static ebisu_zephyr_tls_t tls_config;

static const char state[] = CONFIG_EBISU_SAMPLE_STATE;
static size_t state_read;

#if defined(CONFIG_EBISU_SAMPLE_SNTP)
/* Asks CONFIG_EBISU_SAMPLE_SNTP_SERVER the time, once, waiting up to 5
   seconds: sntp_simple() asks again after 100 ms, and takes the answer to the
   first, if it comes after that, for a wrong one, as with Zephyr 3.7's e1000
   driver in QEMU. 0, or why not. */
static int query_sntp(struct sntp_time* t)
{
    struct zsock_addrinfo hints;
    struct zsock_addrinfo* address = NULL;
    struct sntp_ctx ctx;
    int ret;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    ret = zsock_getaddrinfo(CONFIG_EBISU_SAMPLE_SNTP_SERVER, "123", &hints, &address);
    if (ret != 0 || address == NULL) {
        return ret != 0 ? ret : -ENOENT;
    }
    ret = sntp_init(&ctx, address->ai_addr, address->ai_addrlen);
    zsock_freeaddrinfo(address);
    if (ret < 0) {
        return ret;
    }
    ret = sntp_query(&ctx, 5000, t);
    sntp_close(&ctx);
    return ret;
}

/* Sets the system's time from CONFIG_EBISU_SAMPLE_SNTP_SERVER, trying a few
   times. Without it, mbedTLS takes the time for 1970, before any certificate
   is valid, and refuses each. SNTP's answers aren't authenticated: one
   earlier than the clock's floor, the time it is known not to be earlier
   than, is no time, as it could make an expired certificate valid again. */
static void set_time_of_day(void)
{
    /* The floor, as the clock has it until a server states the time: when
       ebisu's source was built, less a week, or CONFIG_EBISU_SAMPLE_CLOCK_FLOOR
       if later. */
    int64_t floor = 0;
    (void)ebisu_clock_get_time(&device_clock.base, &floor);
    for (int i = 0; i < 3; i++) {
        struct sntp_time t;
        int ret = query_sntp(&t);
        if (ret == 0 && (int64_t)t.seconds < floor) {
            LOG_WRN("ignored the time of day from %s, %lld: earlier than %lld, which it can't be",
                    CONFIG_EBISU_SAMPLE_SNTP_SERVER, (long long)t.seconds, (long long)floor);
            continue;
        }
        if (ret == 0) {
            struct timespec now = { .tv_sec = (time_t)t.seconds, .tv_nsec = 0 };
            if (clock_settime(CLOCK_REALTIME, &now) == 0) {
                LOG_INF("the time of day, from %s: %lld", CONFIG_EBISU_SAMPLE_SNTP_SERVER,
                        (long long)t.seconds);
                return;
            }
            ret = -errno;
        }
        LOG_WRN("failed to take the time of day from %s: %d", CONFIG_EBISU_SAMPLE_SNTP_SERVER,
                ret);
    }
    LOG_ERR("no time of day: each server's certificate will be refused as not yet valid");
}
#endif

static void log_time(void)
{
    int64_t now = 0;
    bool exact = ebisu_clock_get_time(&device_clock.base, &now);
    LOG_INF("the time: %lld, %s", (long long)now, exact ? "exact" : "a lower bound");
}

static const char* or_null(const char* s)
{
    return s[0] == '\0' ? NULL : s;
}

/* For the log. */
static const char* sock_error_name(ebisu_sock_error_t error)
{
    switch (error) {
        case EBISU_SOCK_ERROR_NONE: return "none";
        case EBISU_SOCK_ERROR_DNS: return "dns";
        case EBISU_SOCK_ERROR_CONNECT: return "connect";
        case EBISU_SOCK_ERROR_TLS: return "tls";
        case EBISU_SOCK_ERROR_VERIFY: return "verify";
        case EBISU_SOCK_ERROR_TIMEOUT: return "timeout";
        case EBISU_SOCK_ERROR_CLOSED: return "closed";
        case EBISU_SOCK_ERROR_OTHER: return "other";
        case EBISU_SOCK_ERROR_TLS_MISMATCH: return "tls mismatch";
        case EBISU_SOCK_ERROR_SETUP: return "setup";
    }
    return "?";
}

static void author_updated(const kii_author_t* author, void* userdata)
{
    /* A device that keeps its tokens across a restart saves the author here.
       This sample onboards at each start instead. */
    LOG_INF("author updated: %s", author->author_id);
}

static bool handler_continue(void* task_info, void* userdata)
{
    static kii_mqtt_task_state_t last = KII_MQTT_ST_DISCONTINUED;
    kii_mqtt_task_state_t task_state = ((tio_handler_task_info_t*)task_info)->task_state;
    if (task_state != last && task_state == KII_MQTT_ST_RECV_READY) {
        LOG_INF("handler ready: waiting for commands");
    }
    last = task_state;
    return true;
}

static bool updater_continue(void* task_info, void* userdata)
{
    return true;
}

static void task_exit(void* task_info, void* userdata)
{
    LOG_ERR("%s task exited", (const char*)userdata);
}

static void task_error(tio_code_t code, const char* message, void* userdata)
{
    LOG_WRN("%s: error %d: %s", (const char*)userdata, code, message);
}

static bool action_handler(tio_action_t* action, tio_action_err_t* err,
        tio_action_result_data_t* data, void* userdata)
{
    const tio_action_value_t* value = &action->action_value;
    if (value->type == TIO_TYPE_STRING) {
        LOG_INF("action %.*s %.*s: %.*s",
                (int)action->alias_length, action->alias,
                (int)action->action_name_length, action->action_name,
                (int)value->opaque_value_length, value->param.opaque_value);
    } else {
        LOG_INF("action %.*s %.*s",
                (int)action->alias_length, action->alias,
                (int)action->action_name_length, action->action_name);
    }
    return true;
}

static size_t state_size(void* userdata)
{
    LOG_INF("uploading the state");
    state_read = 0;
    return strlen(state);
}

static size_t state_read_cb(char* buffer, size_t size, void* userdata)
{
    size_t left = strlen(state) - state_read;
    size_t n = size < left ? size : left;
    memcpy(buffer, state + state_read, n);
    state_read += n;
    return n;
}

/* An HTTP client of Zephyr's, over the TLS configuration, logging why a
   request fails. */
static void init_http(ebisu_zephyr_http_t* http, char* recv_buff, char* header_buff)
{
    ebisu_zephyr_http_init(http, &tls_config, recv_buff, HTTP_RECV_BUFF_SIZE, header_buff,
            RESP_HEADER_BUFF_SIZE);
    ebisu_zephyr_http_set_connect_timeout(http, TO_CONNECT_SEC);
    ebisu_zephyr_http_set_logger(http, ebisu_zephyr_logger());
}

static void init_handler(void)
{
    tio_handler_init(&handler);
    tio_handler_set_app(&handler, CONFIG_EBISU_SAMPLE_APP_ID, CONFIG_EBISU_SAMPLE_APP_HOST);
    tio_handler_set_system(&handler, &sample_system.base);
    tio_handler_set_cb_task_continue(&handler, handler_continue, NULL);
    tio_handler_set_cb_task_exit(&handler, task_exit, "handler");
    tio_handler_set_cb_err(&handler, task_error, "handler");

    /* Zephyr's HTTP client sends the handler's requests, keeping its
       connection for the next. */
    init_http(&handler_http, handler_recv_buff, handler_resp_header_buff);
    tio_handler_set_http(&handler, &handler_http.base);
    /* Zephyr's MQTT library connects to the broker, over the port's TLS
       connection, and reads each message into its buffer. */
    ebisu_zephyr_mqtt_init(&handler_mqtt, &tls_config, handler_mqtt_rx, sizeof(handler_mqtt_rx),
            handler_mqtt_tx, sizeof(handler_mqtt_tx), handler_mqtt_message,
            sizeof(handler_mqtt_message));
    ebisu_zephyr_mqtt_set_timeouts(&handler_mqtt, TO_RECV_SEC, TO_SEND_SEC, TO_CONNECT_SEC);
    ebisu_zephyr_mqtt_set_logger(&handler_mqtt, ebisu_zephyr_logger());
    tio_handler_set_mqtt(&handler, &handler_mqtt.base);

    tio_handler_set_http_buff(&handler, handler_http_buff, sizeof(handler_http_buff));
    /* Otherwise each request would take its headers from the heap. */
    tio_handler_set_req_header_buff(&handler, handler_req_header_buff,
            sizeof(handler_req_header_buff));
    tio_handler_set_keep_alive_interval(&handler, HANDLER_KEEP_ALIVE_SEC);
}

static void init_updater(void)
{
    tio_updater_init(&updater);
    tio_updater_set_app(&updater, CONFIG_EBISU_SAMPLE_APP_ID, CONFIG_EBISU_SAMPLE_APP_HOST);
    tio_updater_set_system(&updater, &sample_system.base);
    tio_updater_set_cb_task_continue(&updater, updater_continue, NULL);
    tio_updater_set_cb_task_exit(&updater, task_exit, "updater");
    tio_updater_set_cb_err(&updater, task_error, "updater");

    /* Zephyr's HTTP client sends the updater's requests. */
    init_http(&updater_http, updater_recv_buff, updater_resp_header_buff);
    tio_updater_set_http(&updater, &updater_http.base);

    tio_updater_set_http_buff(&updater, updater_http_buff, sizeof(updater_http_buff));
    tio_updater_set_req_header_buff(&updater, updater_req_header_buff,
            sizeof(updater_req_header_buff));
    tio_updater_set_interval(&updater, CONFIG_EBISU_SAMPLE_UPDATE_PERIOD);
}

int main(void)
{
    /* The network is up: Zephyr's network configuration waited for an
       address, CONFIG_NET_CONFIG_NEED_IPV4. */
    ebisu_zephyr_system_init(&sample_system, CONFIG_EBISU_SAMPLE_TASK_STACK_SIZE,
            TASK_PRIORITY);

    /* The time the server's certificate is checked at, which this sample takes
       from the server, the device having no real-time clock: until the first
       response, the clock has only a floor, a time it is known not to be
       earlier than. The clock has a lock of its own: the connections use it
       while kii may hold the session's. The system gives it as its clock. */
    if (!ebisu_zephyr_lock_init(&clock_lock)) {
        LOG_ERR("failed to create the clock's lock");
        return 0;
    }
    ebisu_server_clock_init(&device_clock, &sample_system.base);
    ebisu_server_clock_set_lock(&device_clock, &clock_lock.base);
    if (CONFIG_EBISU_SAMPLE_CLOCK_FLOOR > 0) {
        ebisu_server_clock_set_floor(&device_clock, CONFIG_EBISU_SAMPLE_CLOCK_FLOOR);
    }
    ebisu_zephyr_system_set_clock(&sample_system, &device_clock.base);
    log_time();

    /* The connections' TLS: the CA certificates, added to Zephyr's
       credentials, checked at the clock's time where Zephyr's TLS sockets
       hand ebisu the certificates, from Zephyr 4.2 on, and otherwise at
       mbedTLS's, which, without a time of day, checks no dates. */
    ebisu_tls_options_t tls_options;
    ebisu_tls_options_init(&tls_options);
    tls_options.ca = ca_pem;
    tls_options.ca_size = sizeof(ca_pem);
#if EBISU_ZEPHYR_TLS_VERIFY_CALLBACK
    tls_options.clock = &device_clock.base;
#elif defined(CONFIG_EBISU_SAMPLE_SNTP)
    /* mbedTLS checks them at the system's time, which SNTP gives. */
    set_time_of_day();
#else
    /* Neither a clock nor a time of day: the port refuses to connect. */
    LOG_ERR("no time to check the server's certificate at: Zephyr's TLS sockets take no clock before 4.2, and there is no time of day without CONFIG_EBISU_SAMPLE_SNTP");
#endif
    tls_options.logger = ebisu_zephyr_logger();
    int error = 0;
    if (!ebisu_zephyr_tls_init_options(&tls_config, &tls_options, &error)) {
        LOG_ERR("failed to set up TLS: %d", error);
        return 0;
    }

    init_handler();
    init_updater();

    /* The handler and the updater share their tokens through the session,
       which renews them as they expire, and each response's date sets the
       clock. */
    kii_session_init(&session);
    if (!ebisu_zephyr_lock_init(&session_lock)) {
        LOG_ERR("failed to create the session's lock");
        return 0;
    }
    kii_session_set_lock(&session, &session_lock.base);
    kii_session_set_system(&session, &sample_system.base);
    kii_session_set_cb_author_updated(&session, author_updated, NULL);
    if (tio_handler_set_session(&handler, &session) != TIO_ERR_OK ||
            tio_updater_set_session(&updater, &session) != TIO_ERR_OK ||
            tio_handler_set_clock(&handler, &device_clock.base) != TIO_ERR_OK ||
            tio_updater_set_clock(&updater, &device_clock.base) != TIO_ERR_OK) {
        LOG_ERR("failed to set the session and the clock");
        return 0;
    }

    /* Used to onboard again when the server refuses the token, or the broker
       the MQTT credentials. */
    kii_session_set_password(&session, CONFIG_EBISU_SAMPLE_VENDOR_THING_ID,
            CONFIG_EBISU_SAMPLE_THING_PASSWORD);
    for (;;) {
        tio_code_t result = tio_handler_onboard(&handler,
                CONFIG_EBISU_SAMPLE_VENDOR_THING_ID,
                CONFIG_EBISU_SAMPLE_THING_PASSWORD,
                or_null(CONFIG_EBISU_SAMPLE_THING_TYPE),
                or_null(CONFIG_EBISU_SAMPLE_FIRMWARE_VERSION),
                NULL,
                NULL);
        if (result == TIO_ERR_OK) {
            break;
        }
        /* Why, if a connection failed. */
        long detail = 0;
        ebisu_sock_error_t sock_error = tio_handler_get_sock_error(&handler, &detail);
        LOG_WRN("failed to onboard: %d, socket error %s, detail %ld; trying again in 10 seconds",
                result, sock_error_name(sock_error), detail);
        log_time();
        k_sleep(K_SECONDS(10));
    }
    LOG_INF("onboarded");
    log_time();

    /* Both take the author from the session. */
    tio_handler_start(&handler, NULL, action_handler, NULL);
    tio_updater_start(&updater, NULL, state_size, NULL, state_read_cb, NULL);
    return 0;
}
