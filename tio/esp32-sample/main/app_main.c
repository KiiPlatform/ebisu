#include <stdio.h>
#include <string.h>

#include <khc.h>
#include <kmqtt.h>
#include <tio.h>
#include <jkii.h>
#include <ebisu_server_clock.h>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>
#include <esp_event.h>
#include <esp_log.h>
#include <esp_netif.h>
#include <nvs_flash.h>
#include <protocol_examples_common.h>

#include "sdkconfig.h"
#include "sock_cb_esp32.h"
#include "sys_cb_esp32.h"

static const char* TAG = "ebisu_sample";

#define HANDLER_HTTP_BUFF_SIZE 4096
#define HANDLER_MQTT_BUFF_SIZE 2048
#define HANDLER_KEEP_ALIVE_SEC 300
#define UPDATER_HTTP_BUFF_SIZE 4096
#define STREAM_BUFF_SIZE 1024
#define RESP_HEADER_BUFF_SIZE 256
/* A request's headers, and a renewal's of the token after them: under 500
   bytes with an app ID of 8 characters and tokens of 43, under 900 with the
   longest kii keeps. */
#define REQ_HEADER_BUFF_SIZE 1024

#define TO_RECV_SEC 15
#define TO_SEND_SEC 15

/* Large, so not on app_main's stack. The handler and the updater run in tasks
   of their own, so each has its own. */
static char handler_http_buff[HANDLER_HTTP_BUFF_SIZE];
static char handler_mqtt_buff[HANDLER_MQTT_BUFF_SIZE];
static char handler_stream_buff[STREAM_BUFF_SIZE];
static char handler_resp_header_buff[RESP_HEADER_BUFF_SIZE];
static char handler_req_header_buff[REQ_HEADER_BUFF_SIZE];
static char updater_http_buff[UPDATER_HTTP_BUFF_SIZE];
static char updater_stream_buff[STREAM_BUFF_SIZE];
static char updater_resp_header_buff[RESP_HEADER_BUFF_SIZE];
static char updater_req_header_buff[REQ_HEADER_BUFF_SIZE];

static tio_handler_t handler;
static tio_updater_t updater;
/* Their HTTP clients. */
static khc_t handler_http;
/* The handler's MQTT client. */
static kmqtt_t handler_mqtt;
static khc_t updater_http;
static kii_session_t session;
static ebisu_server_clock_t device_clock;
static esp32_lock_t clock_lock;
static esp32_lock_t session_lock;
static socket_context_t handler_http_ctx;
static socket_context_t handler_mqtt_ctx;
static socket_context_t updater_http_ctx;

static const char state[] = CONFIG_EBISU_SAMPLE_STATE;
static size_t state_read;

static void log_time(void)
{
    int64_t now = 0;
    bool exact = ebisu_clock_get_time(&device_clock.base, &now);
    ESP_LOGI(TAG, "the time: %lld, %s", (long long)now, exact ? "exact" : "a lower bound");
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
    ESP_LOGI(TAG, "author updated: %s", author->author_id);
}

static bool handler_continue(void* task_info, void* userdata)
{
    static kii_mqtt_task_state_t last = KII_MQTT_ST_DISCONTINUED;
    kii_mqtt_task_state_t task_state = ((tio_handler_task_info_t*)task_info)->task_state;
    if (task_state != last && task_state == KII_MQTT_ST_RECV_READY) {
        ESP_LOGI(TAG, "handler ready: waiting for commands");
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
    ESP_LOGE(TAG, "%s task exited", (const char*)userdata);
}

static void task_error(tio_code_t code, const char* message, void* userdata)
{
    ESP_LOGW(TAG, "%s: error %d: %s", (const char*)userdata, code, message);
}

static bool action_handler(tio_action_t* action, tio_action_err_t* err,
        tio_action_result_data_t* data, void* userdata)
{
    const tio_action_value_t* value = &action->action_value;
    if (value->type == TIO_TYPE_STRING) {
        ESP_LOGI(TAG, "action %.*s %.*s: %.*s",
                (int)action->alias_length, action->alias,
                (int)action->action_name_length, action->action_name,
                (int)value->opaque_value_length, value->param.opaque_value);
    } else {
        ESP_LOGI(TAG, "action %.*s %.*s",
                (int)action->alias_length, action->alias,
                (int)action->action_name_length, action->action_name);
    }
    return true;
}

static size_t state_size(void* userdata)
{
    ESP_LOGI(TAG, "uploading the state");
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

static void init_handler(void)
{
    tio_handler_init(&handler);
    tio_handler_set_app(&handler, CONFIG_EBISU_SAMPLE_APP_ID, CONFIG_EBISU_SAMPLE_APP_HOST);
    tio_handler_set_system(&handler, esp32_system());
    tio_handler_set_cb_task_continue(&handler, handler_continue, NULL);
    tio_handler_set_cb_task_exit(&handler, task_exit, "handler");
    tio_handler_set_cb_err(&handler, task_error, "handler");

    /* khc sends the handler's requests on its socket, waiting with the
       system's delay for one that isn't ready. */
    khc_init(&handler_http);
    khc_set_socket(&handler_http, &handler_http_ctx.base);
    khc_set_system(&handler_http, esp32_system());
    tio_handler_set_http(&handler, &handler_http.base);
    /* kmqtt connects to the broker on its socket, with its receive timeout,
       and reads each message into its buffer. */
    kmqtt_init(&handler_mqtt);
    kmqtt_set_socket(&handler_mqtt, &handler_mqtt_ctx.base, TO_RECV_SEC);
    kmqtt_set_buff(&handler_mqtt, handler_mqtt_buff, sizeof(handler_mqtt_buff));
    kmqtt_set_system(&handler_mqtt, esp32_system());
    tio_handler_set_mqtt(&handler, &handler_mqtt.base);

    tio_handler_set_http_buff(&handler, handler_http_buff, sizeof(handler_http_buff));
    /* Otherwise each request would take these, and its headers, from the
       heap. */
    khc_set_stream_buff(&handler_http, handler_stream_buff, sizeof(handler_stream_buff));
    khc_set_resp_header_buff(&handler_http, handler_resp_header_buff,
            sizeof(handler_resp_header_buff));
    tio_handler_set_req_header_buff(&handler, handler_req_header_buff,
            sizeof(handler_req_header_buff));
    tio_handler_set_keep_alive_interval(&handler, HANDLER_KEEP_ALIVE_SEC);
}

static void init_updater(void)
{
    tio_updater_init(&updater);
    tio_updater_set_app(&updater, CONFIG_EBISU_SAMPLE_APP_ID, CONFIG_EBISU_SAMPLE_APP_HOST);
    tio_updater_set_system(&updater, esp32_system());
    tio_updater_set_cb_task_continue(&updater, updater_continue, NULL);
    tio_updater_set_cb_task_exit(&updater, task_exit, "updater");
    tio_updater_set_cb_err(&updater, task_error, "updater");

    /* khc sends the updater's requests on its socket, waiting with the
       system's delay for one that isn't ready. */
    khc_init(&updater_http);
    khc_set_socket(&updater_http, &updater_http_ctx.base);
    khc_set_system(&updater_http, esp32_system());
    tio_updater_set_http(&updater, &updater_http.base);

    tio_updater_set_http_buff(&updater, updater_http_buff, sizeof(updater_http_buff));
    khc_set_stream_buff(&updater_http, updater_stream_buff, sizeof(updater_stream_buff));
    khc_set_resp_header_buff(&updater_http, updater_resp_header_buff,
            sizeof(updater_resp_header_buff));
    tio_updater_set_req_header_buff(&updater, updater_req_header_buff,
            sizeof(updater_req_header_buff));
    tio_updater_set_interval(&updater, CONFIG_EBISU_SAMPLE_UPDATE_PERIOD);
}

void app_main(void)
{
    ESP_ERROR_CHECK(nvs_flash_init());
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    /* Wi-Fi or Ethernet, as configured. */
    ESP_ERROR_CHECK(example_connect());

    /* The time the server's certificate is checked at, which this sample takes
       from the server, the device having no real-time clock: until the first
       response, the clock has only a floor, a time it is known not to be
       earlier than. The clock has a lock of its own: the socket callbacks use
       it while kii may hold the session's. */
    esp32_lock_init(&clock_lock);
    ebisu_server_clock_init(&device_clock, esp32_system());
    ebisu_server_clock_set_lock(&device_clock, &clock_lock.base);
    if (CONFIG_EBISU_SAMPLE_CLOCK_FLOOR > 0) {
        ebisu_server_clock_set_floor(&device_clock, CONFIG_EBISU_SAMPLE_CLOCK_FLOOR);
    }
    log_time();

    sock_cb_init_context(&handler_http_ctx, TO_RECV_SEC, TO_SEND_SEC, &device_clock.base);
    sock_cb_init_context(&handler_mqtt_ctx, TO_RECV_SEC, TO_SEND_SEC, &device_clock.base);
    sock_cb_init_context(&updater_http_ctx, TO_RECV_SEC, TO_SEND_SEC, &device_clock.base);

    init_handler();
    init_updater();

    /* The handler and the updater share their tokens through the session,
       which renews them as they expire, and each response's date sets the
       clock. */
    kii_session_init(&session);
    esp32_lock_init(&session_lock);
    kii_session_set_lock(&session, &session_lock.base);
    kii_session_set_system(&session, esp32_system());
    kii_session_set_cb_author_updated(&session, author_updated, NULL);
    if (tio_handler_set_session(&handler, &session) != TIO_ERR_OK ||
            tio_updater_set_session(&updater, &session) != TIO_ERR_OK ||
            tio_handler_set_clock(&handler, &device_clock.base) != TIO_ERR_OK ||
            tio_updater_set_clock(&updater, &device_clock.base) != TIO_ERR_OK) {
        ESP_LOGE(TAG, "failed to set the session and the clock");
        return;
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
        ESP_LOGW(TAG, "failed to onboard: %d, socket error %s, detail %ld; trying again in 10 seconds",
                result, sock_error_name(sock_error), detail);
        log_time();
        vTaskDelay(pdMS_TO_TICKS(10000));
    }
    ESP_LOGI(TAG, "onboarded");
    log_time();

    /* Both take the author from the session. */
    tio_handler_start(&handler, NULL, action_handler, NULL);
    tio_updater_start(&updater, NULL, state_size, NULL, state_read_cb, NULL);
}
