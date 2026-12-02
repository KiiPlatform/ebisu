/* The linux sample, example.c, on the Win32 API: the same tasks, callbacks
   and command line, with a console control handler for Ctrl-C, Winsock and
   Schannel for the connections, and Win32 threads for the tasks. */

#include "example.h"

#include <winsock2.h>
#include <windows.h>

#include <khc.h>
#include <kmqtt.h>
#include <tio.h>
#include <jkii.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ebisu_loggers.h"
#include "ebisu_platform_socket.h"
#include "ebisu_win32.h"

static void print_help(void) {
    printf("sub commands: [onboard|update]\n\n");
    printf("to see detail usage of sub command, execute win32app {subcommand} --help\n\n");

    printf("onboard with vendor-thing-id\n");
    printf("win32app onboard --vendor-thing-id={vendor thing id} --password={password}\n\n");
}

static void print_onboard_usage(void) {
    printf("usage: \n");
    printf("onboard --vendor-thing-id={ID of the thing} --password={password of the thing}\n");
}

/* Set by the console control handler, which runs on a thread of its own, and
   by the tasks' exit callbacks, which run on theirs. */
static volatile LONG term_flag = 0;
static volatile LONG handler_terminated = 0;
static volatile LONG updater_terminated = 0;

static void set_flag(volatile LONG* flag) {
    InterlockedExchange(flag, 1);
}

static int is_set(volatile LONG* flag) {
    return InterlockedCompareExchange(flag, 0, 0) != 0;
}

static bool _handler_continue(void* task_info, void* userdata) {
    return !is_set(&term_flag);
}

static bool _updater_continue(void* task_info, void* userdata) {
    return !is_set(&term_flag);
}

static void _handler_exit(void* task_info, void* userdata) {
    printf("_handler_exit called\n");
    set_flag(&handler_terminated);
}

static void _updater_exit(void* task_info, void* userdata) {
    printf("_updater_exit called\n");
    set_flag(&updater_terminated);
}

/* Ctrl-C and Ctrl-Break ask the tasks to stop, and main() waits for them.
   Anything else, such as the console window closing, is left to the default
   handler, which ends the process. */
static BOOL WINAPI console_ctrl_handler(DWORD ctrl_type) {
    switch (ctrl_type) {
        case CTRL_C_EVENT:
        case CTRL_BREAK_EVENT:
            set_flag(&term_flag);
            return TRUE;
        default:
            return FALSE;
    }
}

static ebisu_win32_lock_t session_lock;

static void author_updated_callback(const kii_author_t* author, void* userdata)
{
    /* A device that keeps its tokens across a restart saves the author here.
       This sample onboards at each start instead. */
    printf("author updated: %s\n", author->author_id);
}

static void updater_init(
        tio_updater_t* updater,
        char* buffer,
        int buffer_size,
        khc_t* http,
        ebisu_socket_t* sock)
{
    tio_updater_init(updater);

    tio_updater_set_app(updater, KII_APP_ID, KII_APP_HOST);

    tio_updater_set_system(updater, ebisu_win32_system());

    tio_updater_set_http_buff(updater, buffer, buffer_size);

    /* khc sends the updater's requests on the socket, waiting with the
       system's delay for one that isn't ready. */
    khc_init(http);
    khc_set_socket(http, sock);
    khc_set_system(http, ebisu_win32_system());
    tio_updater_set_http(updater, &http->base);

    tio_updater_set_interval(updater, UPDATE_PERIOD_SEC);

    tio_updater_set_cb_task_continue(updater, _updater_continue, NULL);
    tio_updater_set_cb_task_exit(updater, _updater_exit, NULL);
}

static const char send_file[] = "state.json";

typedef struct {
    size_t file_size;
    size_t file_read;
} updater_file_context_t;

static size_t updater_cb_state_size(void* userdata)
{
    WIN32_FILE_ATTRIBUTE_DATA attrs;
    updater_file_context_t* ctx = (updater_file_context_t*)userdata;

    printf("Send state\n");
    if (GetFileAttributesExA(send_file, GetFileExInfoStandard, &attrs)) {
        ULONGLONG size =
            ((ULONGLONG)attrs.nFileSizeHigh << 32) | attrs.nFileSizeLow;
        ctx->file_size = (size_t)size;
        ctx->file_read = 0;
        return ctx->file_size;
    } else {
        printf("failed to get stat\n");
    }
    return 0;
}

static size_t updater_cb_read(char *buffer, size_t size, void *userdata)
{
    updater_file_context_t* ctx = (updater_file_context_t*)userdata;
    FILE* fp;

    fp = fopen(send_file, "rb");
    if (fp == NULL) {
        printf("fopen error.\n");
        return 0;
    }

    if (fseek(fp, (long)ctx->file_read, SEEK_SET) != 0) {
        printf("fseek error.\n");
        fclose(fp);
        return 0;
    }

    size_t read_size = fread(buffer, 1, size, fp);
    if (read_size > 0) {
        ctx->file_read += read_size;
    }

    fclose(fp);

    /* size_t is 64 bits and long 32 on 64-bit Windows. */
    printf("updater_cb_read: %lu / %lu\n",
            (unsigned long)ctx->file_read, (unsigned long)ctx->file_size);
    return read_size;
}

static bool pushed_message_callback(const char* message, size_t message_length, void* userdata)
{
    printf("pushed_message_callback called,\n");
    printf("%.*s\n", (int)message_length, message);
    return false;
}

static void handler_init(
        tio_handler_t* handler,
        char* http_buffer,
        int http_buffer_size,
        khc_t* http,
        ebisu_socket_t* http_sock,
        char* mqtt_buffer,
        int mqtt_buffer_size,
        kmqtt_t* mqtt,
        ebisu_socket_t* mqtt_sock)
{
    tio_handler_init(handler);

    tio_handler_set_app(handler, KII_APP_ID, KII_APP_HOST);

    tio_handler_set_cb_push(handler, pushed_message_callback, NULL);

    tio_handler_set_system(handler, ebisu_win32_system());

    khc_init(http);
    khc_set_socket(http, http_sock);
    khc_set_system(http, ebisu_win32_system());
    tio_handler_set_http(handler, &http->base);
    /* kmqtt connects to the broker on its socket, with its receive timeout,
       and reads each message into its buffer. */
    kmqtt_init(mqtt);
    kmqtt_set_socket(mqtt, mqtt_sock, TO_RECV_SEC);
    kmqtt_set_buff(mqtt, mqtt_buffer, mqtt_buffer_size);
    kmqtt_set_system(mqtt, ebisu_win32_system());
    tio_handler_set_mqtt(handler, &mqtt->base);

    tio_handler_set_http_buff(handler, http_buffer, http_buffer_size);

    tio_handler_set_keep_alive_interval(handler, HANDLER_KEEP_ALIVE_SEC);

    tio_handler_set_cb_task_continue(handler, _handler_continue, NULL);
    tio_handler_set_cb_task_exit(handler, _handler_exit, NULL);
}

static bool tio_action_handler(tio_action_t* action, tio_action_err_t* err, tio_action_result_data_t* data, void* userdata)
{
    printf("tio_action_handler called\n");
    printf("%.*s: %.*s\n", (int)action->alias_length, action->alias,(int)action->action_name_length, action->action_name);
    return true;
}

/* If argv[*index] is --name=value, or --name followed by the value in the
   next argument, as getopt_long() takes them, returns 1 with the value in
   *value, past which *index is moved. Returns 0 if it is another option, and
   -1 if it is this one without a value. */
static int match_option(int argc, char** argv, int* index, const char* name,
        char** value)
{
    const char* arg = argv[*index];
    size_t name_len = strlen(name);
    if (strncmp(arg, "--", 2) != 0 || strncmp(arg + 2, name, name_len) != 0) {
        return 0;
    }
    const char* rest = arg + 2 + name_len;
    if (*rest == '=') {
        *value = (char*)rest + 1;
        return 1;
    }
    if (*rest != '\0') {
        return 0;
    }
    if (*index + 1 >= argc) {
        printf("option '--%s' requires an argument\n", name);
        return -1;
    }
    *index += 1;
    *value = argv[*index];
    return 1;
}

int main(int argc, char** argv)
{
    /* The tasks print from threads of their own. Make what they print
       appear as they print it, also through a pipe: the Windows C runtime
       buffers fully there, and has no line buffering to ask for. */
    setvbuf(stdout, NULL, _IONBF, 0);

    if (argc < 2) {
        printf("too few arguments.\n");
        print_help();
        return 1;
    }

    /* Parse command. getopt_long() is not part of the Windows C runtime. */
    char* subc = argv[1];
    char* vendorThingID = NULL;
    char* password = NULL;
    if (strcmp(subc, "onboard") == 0) {
        for (int i = 2; i < argc; ++i) {
            int matched;
            if ((matched = match_option(argc, argv, &i, "vendor-thing-id", &vendorThingID)) != 0) {
                if (matched < 0) {
                    return 1;
                }
                printf("option vendor-thing-id : %s\n", vendorThingID);
            } else if ((matched = match_option(argc, argv, &i, "password", &password)) != 0) {
                if (matched < 0) {
                    return 1;
                }
                // Not the password itself, which a terminal's scrollback
                // and a service's log keep.
                printf("option password : (given)\n");
            } else if (strcmp(argv[i], "--help") == 0) {
                print_onboard_usage();
                return 0;
            } else {
                printf("unrecognized option '%s'\n", argv[i]);
                printf("unexpected usage.\n");
                print_onboard_usage();
                return 1;
            }
        }
        if (vendorThingID == NULL) {
            printf("neither vendor-thing-id is specified.\n");
            return 1;
        }
        if (password == NULL) {
            printf("password is not specified.\n");
            return 1;
        }
    } else {
        print_help();
        return strcmp(subc, "--help") == 0 || strcmp(subc, "help") == 0 ? 0 : 1;
    }

    // Ctrl-C, in place of the linux sample's SIGINT handler.
    if (!SetConsoleCtrlHandler(console_ctrl_handler, TRUE)) {
        printf("failed to register the console control handler\n");
        return 1;
    }

    WSADATA wsa_data;
    int wsa_err = WSAStartup(MAKEWORD(2, 2), &wsa_data);
    if (wsa_err != 0) {
        printf("WSAStartup failed: %d\n", wsa_err);
        return 1;
    }

    /* The time the server's certificate is checked at: the system's, which
       keeps it. A device without a real-time clock takes it from the server
       instead, with an ebisu_server_clock_t, as the FreeRTOS sample does. */
    ebisu_clock_t* clock = ebisu_system_clock(ebisu_win32_system());
    ebisu_win32_lock_init(&session_lock);

    /* Why a connection failed, to stderr: the sockets log nothing without a
       logger. */
    ebisu_stdio_logger_t to_stderr;
    ebisu_stdio_logger_init(&to_stderr, stderr, EBISU_LOG_WARNING);

    /* The sockets, with TLS, of the ports the build picked, set up from
       options: the configuration they share checks the server's certificate
       at the clock's time, against the system's CA certificates. */
    ebisu_tls_options_t tls_options;
    ebisu_tls_options_init(&tls_options);
    tls_options.clock = clock;
    tls_options.logger = &to_stderr.base;
    ebisu_platform_tls_t tls;
    if (!ebisu_platform_tls_init(&tls, &tls_options, NULL)) {
        printf("failed to set up TLS.\n");
        exit(1);
    }
    ebisu_socket_options_t socket_options;
    ebisu_socket_options_init(&socket_options);
    socket_options.to_recv = TO_RECV_SEC;
    socket_options.to_send = TO_SEND_SEC;
    socket_options.logger = &to_stderr.base;
    ebisu_platform_tls_socket_t updater_http_sock;
    ebisu_platform_tls_socket_t handler_http_sock;
    ebisu_platform_tls_socket_t handler_mqtt_sock;
    ebisu_socket_t* updater_http_socket =
        ebisu_platform_tls_socket_init(&updater_http_sock, &tls, &socket_options);
    ebisu_socket_t* handler_http_socket =
        ebisu_platform_tls_socket_init(&handler_http_sock, &tls, &socket_options);
    ebisu_socket_t* handler_mqtt_socket =
        ebisu_platform_tls_socket_init(&handler_mqtt_sock, &tls, &socket_options);
    if (updater_http_socket == NULL || handler_http_socket == NULL ||
            handler_mqtt_socket == NULL) {
        printf("failed to set the sockets up.\n");
        exit(1);
    }

    tio_updater_t updater;
    khc_t updater_http;

    updater_file_context_t updater_file_ctx;

    char updater_buff[UPDATER_HTTP_BUFF_SIZE];
    memset(updater_buff, 0x00, sizeof(char) * UPDATER_HTTP_BUFF_SIZE);
    updater_init(
            &updater,
            updater_buff,
            UPDATER_HTTP_BUFF_SIZE,
            &updater_http,
            updater_http_socket);

    tio_handler_t handler;

    khc_t handler_http;

    kmqtt_t handler_mqtt;

    char handler_http_buff[HANDLER_HTTP_BUFF_SIZE];
    memset(handler_http_buff, 0x00, sizeof(char) * HANDLER_HTTP_BUFF_SIZE);

    char handler_mqtt_buff[HANDLER_MQTT_BUFF_SIZE];
    memset(handler_mqtt_buff, 0x00, sizeof(char) * HANDLER_MQTT_BUFF_SIZE);

    handler_init(
            &handler,
            handler_http_buff,
            HANDLER_HTTP_BUFF_SIZE,
            &handler_http,
            handler_http_socket,
            handler_mqtt_buff,
            HANDLER_MQTT_BUFF_SIZE,
            &handler_mqtt,
            handler_mqtt_socket);

    /* The handler and the updater share their tokens through the session,
       which renews them as they expire. */
    kii_session_t session;
    kii_session_init(&session);
    kii_session_set_lock(&session, &session_lock.base);
    kii_session_set_system(&session, ebisu_win32_system());
    kii_session_set_cb_author_updated(&session, author_updated_callback, NULL);
    if (tio_handler_set_session(&handler, &session) != TIO_ERR_OK ||
            tio_updater_set_session(&updater, &session) != TIO_ERR_OK) {
        printf("failed to set the session.\n");
        WSACleanup();
        return 1;
    }
    /* Used to onboard again when the server refuses the token, or the broker
       the MQTT credentials. */
    kii_session_set_password(&session, vendorThingID, password);

    tio_code_t result = tio_handler_onboard(
            &handler,
            vendorThingID,
            password,
            NULL,
            NULL,
            NULL,
            NULL);
    if (result != TIO_ERR_OK) {
        printf("failed to onboard.\n");
        WSACleanup();
        return 1;
    }
    printf("Onboarding succeeded!\n");

    /* Both take the author from the session. */
    result = tio_handler_start(&handler, NULL, tio_action_handler, NULL);
    if (result != TIO_ERR_OK) {
        printf("failed to start the handler task.\n");
        WSACleanup();
        return 1;
    }
    result = tio_updater_start(
            &updater,
            NULL,
            updater_cb_state_size,
            &updater_file_ctx,
            updater_cb_read,
            &updater_file_ctx);
    int exit_code = 0;
    if (result != TIO_ERR_OK) {
        /* Stop the handler task, which is running, and wait for it below. */
        printf("failed to start the updater task.\n");
        set_flag(&term_flag);
        set_flag(&updater_terminated);
        exit_code = 1;
    }

    int disp_msg = 0;
    while (!(is_set(&handler_terminated) && is_set(&updater_terminated))) {
        Sleep(1000);
        if (is_set(&term_flag) && !disp_msg) {
            printf("Waiting for exiting tasks...\n");
            disp_msg = 1;
        }
    }

    WSACleanup();
    return exit_code;
}
