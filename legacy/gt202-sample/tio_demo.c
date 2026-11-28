#include "tio_demo.h"

#include <stdio.h>
#include <mutex.h>

#include "main.h"
#include "khc.h"
#include "kmqtt.h"
#include "tio.h"
#include "tio_task_impl.h"
#include "tio_socket_impl.h"

#if READ_HOST_MEMORY
extern int_32 __END_BSS;
extern int_32 __START_BSS;
extern int_32 __END_TEXT;
extern int_32 __START_TEXT;
extern int_32 __END_DATA;
extern int_32 __START_DATA;
extern int_32 __END_RODATA;
extern int_32 __START_RODATA;
#endif

const char KII_APP_ID[] = "your-app-id";
const char KII_APP_HOST[] = "api-jp.kii.com";
const char VENDOR_ID[] = "your-vendor-thing-id";
const char VENDOR_PASS[] = "your-thing-password";

#define HANDLER_HTTP_BUFF_SIZE 2048
#define HANDLER_MQTT_BUFF_SIZE 2048
#define HANDLER_KEEP_ALIVE_SEC 300

#define UPDATER_HTTP_BUFF_SIZE 2048
#define UPDATE_PERIOD_SEC 60

#define TO_RECV_SEC 15
#define TO_SEND_SEC 15

bool term_flag = false;
bool handler_terminated = false;
bool updater_terminated = false;

bool _handler_continue(void* task_info, void* userdata) {
    if (term_flag) {
        return false;
    } else {
        return true;
    }
}

bool _updater_continue(void* task_info, void* userdata) {
    if (term_flag) {
        return false;
    } else {
        return true;
    }
}

void _handler_exit(void* task_info, void* userdata) {
    printf("_handler_exit called\n");
    handler_terminated = true;
}

void _updater_exit(void* task_info, void* userdata) {
    printf("_updater_exit called\n");
    updater_terminated = true;
}

void updater_init(
        tio_updater_t* updater,
        char* buffer,
        int buffer_size,
        socket_context_t* sock_ssl_ctx)
{
    tio_updater_init(updater);

    tio_updater_set_app(updater, KII_APP_ID, KII_APP_HOST);

    tio_updater_set_system(updater, gt202_system());

    tio_updater_set_http_buff(updater, buffer, buffer_size);

    /* khc sends the updater's requests on its socket: one updater, so one
       khc, kept for as long as the program runs. */
    static khc_t http;
    khc_init(&http);
    khc_set_socket(&http, &sock_ssl_ctx->base);
    khc_set_system(&http, gt202_system());
    tio_updater_set_http(updater, &http.base);

    tio_updater_set_interval(updater, UPDATE_PERIOD_SEC);

    tio_updater_set_cb_task_continue(updater, _updater_continue, NULL);
    tio_updater_set_cb_task_exit(updater, _updater_exit, NULL);

#if CONNECT_SSL
    // no need to set value, this is default.
    //tio_updater_enable_insecure_http(updater, false);
#else
    tio_updater_enable_insecure_http(updater, true);
#endif
}

const char send_state[] = "{\"AirconAlias\":{\"RoomTemperature\":17,\"PresetTemperature\":17}}";

typedef struct {
    size_t max_size;
    size_t read_size;
} updater_context_t;

size_t updater_cb_state_size(void* userdata)
{
    updater_context_t* ctx = (updater_context_t*)userdata;
    ctx->max_size = strlen(send_state);
    ctx->read_size = 0;
    printf("state_size: %d\n", ctx->max_size);
    return ctx->max_size;
}

size_t updater_cb_read(char *buffer, size_t size, void *userdata)
{
    updater_context_t* ctx = (updater_context_t*)userdata;
    size_t read_size = sprintf(buffer, "%.*s", size, &send_state[ctx->read_size]);
    ctx->read_size += read_size;
    printf("state_read: %d\n", read_size);
    return read_size;
}

bool pushed_message_callback(const char* message, size_t message_length, void* userdata)
{
    printf("pushed_message_callback called,\n");
    printf("%.*s\n", (int)message_length, message);
    return false;
}

void handler_init(
        tio_handler_t* handler,
        char* http_buffer,
        int http_buffer_size,
        socket_context_t* http_ssl_ctx,
        char* mqtt_buffer,
        int mqtt_buffer_size,
        socket_context_t* mqtt_ssl_ctx)
{
    tio_handler_init(handler);

    tio_handler_set_app(handler, KII_APP_ID, KII_APP_HOST);

    tio_handler_set_cb_push(handler, pushed_message_callback, NULL);

    tio_handler_set_system(handler, gt202_system());

    /* The same for the handler. */
    static khc_t http;
    khc_init(&http);
    khc_set_socket(&http, &http_ssl_ctx->base);
    khc_set_system(&http, gt202_system());
    tio_handler_set_http(handler, &http.base);
    /* kmqtt connects to the broker on its socket: one handler, so one kmqtt,
       kept for as long as the program runs. */
    static kmqtt_t mqtt;
    kmqtt_init(&mqtt);
    kmqtt_set_socket(&mqtt, &mqtt_ssl_ctx->base, TO_RECV_SEC);
    kmqtt_set_buff(&mqtt, mqtt_buffer, mqtt_buffer_size);
    kmqtt_set_system(&mqtt, gt202_system());
    tio_handler_set_mqtt(handler, &mqtt.base);

    tio_handler_set_http_buff(handler, http_buffer, http_buffer_size);

    tio_handler_set_keep_alive_interval(handler, HANDLER_KEEP_ALIVE_SEC);

    tio_handler_set_cb_task_continue(handler, _handler_continue, NULL);
    tio_handler_set_cb_task_exit(handler, _handler_exit, NULL);

#if CONNECT_SSL
    // no need to set value, this is default.
    //tio_handler_enable_insecure_http(handler, false);
    //tio_handler_enable_insecure_mqtt(handler, false);
#else
    tio_handler_enable_insecure_http(handler, true);
    tio_handler_enable_insecure_mqtt(handler, true);
#endif
}

void author_updated_callback(const kii_author_t* author, void* userdata)
{
    // A device that keeps its tokens across a restart saves the author here.
    // This sample onboards at each start instead.
    printf("author updated: %s\n", author->author_id);
}

bool tio_action_handler(tio_action_t* action, tio_action_err_t* err, tio_action_result_data_t* data, void* userdata)
{
    printf("tio_action_handler called\n");
    printf("%.*s: %.*s\n", (int)action->alias_length, action->alias,(int)action->action_name_length, action->action_name);
#if READ_HOST_MEMORY
    printf("text   : %d bytes\n", (int_32)&__END_TEXT - (int_32)&__START_TEXT);
    printf("bss    : %d bytes\n", (int_32)&__END_BSS - (int_32)&__START_BSS);
    printf("data   : %d bytes\n", (int_32)&__END_DATA - (int_32)&__START_DATA);
    printf("rodata : %d bytes\n", (int_32)&__END_RODATA - (int_32)&__START_RODATA);
#endif
    return true;
}

static void show_help()
{
    printf("commands: \n");
    printf(" help\n\t show this help.\n");
    printf(" onboard\n\t onboard this.\n");
#if READ_HOST_MEMORY
    printf("text   : %d bytes\n", (int_32)&__END_TEXT - (int_32)&__START_TEXT);
    printf("bss    : %d bytes\n", (int_32)&__END_BSS - (int_32)&__START_BSS);
    printf("data   : %d bytes\n", (int_32)&__END_DATA - (int_32)&__START_DATA);
    printf("rodata : %d bytes\n", (int_32)&__END_RODATA - (int_32)&__START_RODATA);
#endif
}

#define CMD_INDEX 1

static gt202_lock_t session_lock;
static kii_session_t session;

int tio_main(int argc, char *argv[])
{
    if (argc < CMD_INDEX + 1 || ATH_STRCMP(argv[CMD_INDEX], "help") == 0)
    {
        show_help();
        return A_OK;
    }

    if(ATH_STRCMP(argv[CMD_INDEX], "onboard") == 0)
    {
#if CONNECT_SSL
        ssl_ctx_init();
#endif

        tio_updater_t* updater = malloc(sizeof(tio_updater_t));

        socket_context_t updater_http_ctx;
        sock_cb_init_http(&updater_http_ctx, TO_RECV_SEC, TO_SEND_SEC);

        updater_context_t updater_ctx;

        char* updater_buff = malloc(UPDATER_HTTP_BUFF_SIZE);
        memset(updater_buff, 0x00, sizeof(char) * UPDATER_HTTP_BUFF_SIZE);
        updater_init(
                updater,
                updater_buff,
                UPDATER_HTTP_BUFF_SIZE,
                &updater_http_ctx);

        tio_handler_t* handler = malloc(sizeof(tio_handler_t));

        socket_context_t handler_http_ctx;
        sock_cb_init_http(&handler_http_ctx, TO_RECV_SEC, TO_SEND_SEC);

        socket_context_t handler_mqtt_ctx;
        sock_cb_init_mqtt(&handler_mqtt_ctx, TO_RECV_SEC, TO_SEND_SEC);

        char* handler_http_buff = malloc(HANDLER_HTTP_BUFF_SIZE);
        memset(handler_http_buff, 0x00, sizeof(char) * HANDLER_HTTP_BUFF_SIZE);

        char* handler_mqtt_buff = malloc(HANDLER_MQTT_BUFF_SIZE);
        memset(handler_mqtt_buff, 0x00, sizeof(char) * HANDLER_MQTT_BUFF_SIZE);

        handler_init(
                handler,
                handler_http_buff,
                HANDLER_HTTP_BUFF_SIZE,
                &handler_http_ctx,
                handler_mqtt_buff,
                HANDLER_MQTT_BUFF_SIZE,
                &handler_mqtt_ctx);

        // The handler and the updater share their tokens through the session,
        // which renews them as they expire.
        if (gt202_lock_init(&session_lock) != MQX_EOK) {
            printf("failed to init the session mutex.\n");
            return A_OK;
        }
        kii_session_init(&session);
        kii_session_set_lock(&session, &session_lock.base);
        kii_session_set_system(&session, gt202_system());
        kii_session_set_cb_author_updated(&session, author_updated_callback, NULL);
        // Used to onboard again when the server refuses the token, or the broker
        // the MQTT credentials.
        kii_session_set_password(&session, VENDOR_ID, VENDOR_PASS);
        if (tio_handler_set_session(handler, &session) != TIO_ERR_OK ||
                tio_updater_set_session(updater, &session) != TIO_ERR_OK) {
            printf("failed to set the session.\n");
            return A_OK;
        }

        tio_code_t result = tio_handler_onboard(
                handler,
                VENDOR_ID,
                VENDOR_PASS,
                NULL,
                NULL,
                NULL,
                NULL);
        if (result != TIO_ERR_OK) {
            printf("[%d] failed to onboard.\n", result);
            return A_OK;
        } else {
            printf("succeed to onboard.\n");
        }

        // Both take the author from the session.
        tio_handler_start(handler, NULL, tio_action_handler, NULL);
        tio_updater_start(
                updater,
                NULL,
                updater_cb_state_size,
                &updater_ctx,
                updater_cb_read,
                &updater_ctx);
        while(1) {
            _time_delay(1000);
        }

        free(updater);
        free(updater_buff);
        free(handler);
        free(handler_http_buff);
        free(handler_mqtt_buff);

#if CONNECT_SSL
        ssl_ctx_close();
#endif
    }

    return A_OK;
}

