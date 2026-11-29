#!/bin/bash
# Builds ebisu without khc and kmqtt, its HTTP and MQTT clients, as
# -DEBISU_KHC=OFF -DEBISU_KMQTT=OFF leave them out for an application that gives
# kii and tio clients of its own: what is left builds, and its tests pass.
# Installs it, and checks that neither is there, nor needed. Then builds a
# program against the installed copy, through its CMake package and through
# pkg-config, with an HTTP client and an MQTT client of its own, and runs both:
# kii sends a request, and its push task receives a message, through them.
# Last, builds a program that connects through the ports' sockets alone, plain
# TCP and over TLS, as an application does for a protocol of its own, and runs
# it: neither the ports nor the sockets need the clients.
# Needs CMake, a C compiler, pkg-config, nm and OpenSSL's headers, for the
# OpenSSL port.
#
# Usage: without_clients.sh
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

cmake -S "$root" -B "$work/build" -DCMAKE_BUILD_TYPE=Release -DEBISU_KHC=OFF -DEBISU_KMQTT=OFF \
    > "$work/configure.log" || { cat "$work/configure.log"; exit 1; }
cmake --build "$work/build" -j"$(nproc)" > "$work/build.log" || { cat "$work/build.log"; exit 1; }
ctest --test-dir "$work/build" -L small -j"$(nproc)" --output-on-failure
cmake --install "$work/build" --prefix "$work/prefix" > /dev/null
libdir=$(dirname "$(find "$work/prefix" -name 'ebisu-kii.pc')")/..

# Neither client is installed, nor anything of them.
left=$(find "$work/prefix" \( -name '*khc*' -o -name '*kmqtt*' \) -print)
if [ -n "$left" ]; then
    echo "installed without khc and kmqtt, yet there are:" >&2
    echo "$left" >&2
    exit 1
fi
# Nor does any library need them.
for lib in "$libdir"/libebisu_*.so; do
    if nm -D --undefined-only "$lib" | grep -E ' (khc|kmqtt)_'; then
        echo "$(basename "$lib") needs khc's or kmqtt's symbols" >&2
        exit 1
    fi
done

major=$(sed -n 's/^find_package(ebisu \([0-9][0-9]*\) CONFIG REQUIRED)$/\1/p' "$root/README.md")

mkdir "$work/consumer"
cat > "$work/consumer/main.c" <<'SOURCE'
#include <kii.h>
#include <tio.h>
#include <stdio.h>
#include <string.h>

/* An HTTP client of the program's own, in place of khc: each request gets a
   200 with a JSON object. */
typedef struct {
    ebisu_http_t base;
    int requests;
} http_t;

static ebisu_http_code_t perform(ebisu_http_t* self, const ebisu_http_request_t* request,
        const ebisu_http_handler_t* handler, ebisu_http_response_t* out)
{
    static const char header[] = "content-type: application/json";
    static const char body[] = "{\"pong\":true}";
    http_t* http = (http_t*)self;
    (void)request;
    ++http->requests;
    out->status = 200;
    out->header_skipped = false;
    out->sock_error = EBISU_SOCK_ERROR_NONE;
    out->sock_error_detail = 0;
    if (handler->read_body != NULL) {
        char buffer[64];
        size_t length = 0;
        do {
            if (!handler->read_body(buffer, sizeof(buffer), &length, handler->userdata)) {
                return EBISU_HTTP_ERR_READ_CALLBACK;
            }
        } while (length > 0);
    }
    if (!handler->on_response(200, handler->userdata)) {
        return EBISU_HTTP_ERR_HEADER_CALLBACK;
    }
    if (!handler->on_header(header, sizeof(header) - 1, handler->userdata)) {
        return EBISU_HTTP_ERR_HEADER_CALLBACK;
    }
    if (!handler->on_body(body, sizeof(body) - 1, handler->userdata)) {
        return EBISU_HTTP_ERR_BODY_CALLBACK;
    }
    return EBISU_HTTP_OK;
}

/* An MQTT client of the program's own, in place of kmqtt: the broker accepts,
   grants what is asked for, and sends one message. */
typedef struct {
    ebisu_mqtt_t base;
    int messages_sent;
} mqtt_t;

static void status_ok(ebisu_mqtt_status_t* status)
{
    if (status != NULL) {
        memset(status, 0, sizeof(*status));
    }
}

static ebisu_mqtt_code_t mqtt_connect(ebisu_mqtt_t* self, const ebisu_mqtt_connect_t* connect,
        ebisu_mqtt_status_t* status)
{
    (void)self;
    (void)connect;
    status_ok(status);
    return EBISU_MQTT_OK;
}

static ebisu_mqtt_code_t mqtt_subscribe(ebisu_mqtt_t* self,
        const ebisu_mqtt_subscription_t* subscriptions, size_t count,
        const ebisu_mqtt_handler_t* handler, uint8_t* granted, ebisu_mqtt_status_t* status)
{
    size_t i;
    (void)self;
    (void)handler;
    for (i = 0; i < count; ++i) {
        granted[i] = subscriptions[i].qos;
    }
    status_ok(status);
    return EBISU_MQTT_OK;
}

static ebisu_mqtt_code_t mqtt_publish(ebisu_mqtt_t* self, const ebisu_mqtt_message_t* message,
        uint16_t* packet_id, ebisu_mqtt_status_t* status)
{
    (void)self;
    (void)message;
    if (packet_id != NULL) {
        *packet_id = 0;
    }
    status_ok(status);
    return EBISU_MQTT_OK;
}

static ebisu_mqtt_code_t mqtt_wait(ebisu_mqtt_t* self, uint32_t timeout_ms,
        const ebisu_mqtt_handler_t* handler, ebisu_mqtt_status_t* status)
{
    mqtt_t* mqtt = (mqtt_t*)self;
    (void)timeout_ms;
    status_ok(status);
    if (mqtt->messages_sent == 0) {
        ebisu_mqtt_message_t message;
        memset(&message, 0, sizeof(message));
        message.topic = "t";
        message.topic_length = 1;
        message.payload = "hello";
        message.payload_length = 5;
        ++mqtt->messages_sent;
        handler->on_message(&message, handler->userdata);
    }
    return EBISU_MQTT_OK;
}

static void mqtt_disconnect(ebisu_mqtt_t* self)
{
    (void)self;
}

/* The task runs in the caller's, to its end. */
static ebisu_task_code_t task_create(ebisu_system_t* self, const char* name,
        EBISU_TASK_ENTRY entry, void* param)
{
    (void)self;
    (void)name;
    entry(param);
    return EBISU_TASK_OK;
}

static void delay_ms(ebisu_system_t* self, uint32_t ms)
{
    (void)self;
    (void)ms;
}

static int messages = 0;
static int exits = 0;

static void on_message(const kii_mqtt_message_t* message, void* userdata)
{
    (void)userdata;
    if (message->payload_length == 5 && memcmp(message->payload, "hello", 5) == 0) {
        ++messages;
    }
}

static bool task_continue(void* task_info, void* userdata)
{
    (void)task_info;
    (void)userdata;
    return messages == 0;
}

static void task_exit(void* task_info, void* userdata)
{
    (void)task_info;
    (void)userdata;
    ++exits;
}

int main(void)
{
    static const ebisu_http_ops_t http_ops = { perform };
    static const ebisu_mqtt_ops_t mqtt_ops = {
        mqtt_connect, mqtt_subscribe, mqtt_publish, mqtt_wait, mqtt_disconnect
    };
    static const ebisu_system_ops_t system_ops = { task_create, delay_ms, NULL };
    static char buff[1024];
    http_t http = { { &http_ops }, 0 };
    mqtt_t mqtt = { { &mqtt_ops }, 0 };
    ebisu_system_t system = { &system_ops };
    kii_mqtt_endpoint_t endpoint;
    kii_t kii;
    tio_handler_t handler;

    kii_init(&kii);
    kii_set_site(&kii, "api.example.com");
    kii_set_app_id(&kii, "app");
    kii_set_buff(&kii, buff, sizeof(buff));
    kii_set_http(&kii, &http.base);
    kii_set_mqtt(&kii, &mqtt.base);
    kii_set_system(&kii, &system);
    kii_set_cb_mqtt_message(&kii, on_message, NULL);
    kii_set_cb_task_continue(&kii, task_continue, NULL);
    kii_set_cb_task_exit(&kii, task_exit, NULL);

    if (kii_api_call_start(&kii, "GET", "/api/apps/app/ping", NULL, false) != KII_ERR_OK ||
            kii_api_call_run(&kii) != KII_ERR_OK || kii_get_resp_status(&kii) != 200 ||
            kii_get_resp_body_length(&kii) != 13) {
        printf("the request failed\n");
        return 1;
    }

    memset(&endpoint, 0, sizeof(endpoint));
    strcpy(endpoint.host, "broker.example.com");
    strcpy(endpoint.topic, "t");
    strcpy(endpoint.username, "u");
    strcpy(endpoint.password, "p");
    endpoint.port_ssl = 8883;
    if (kii_start_mqtt_task_with_endpoint(&kii, &endpoint, 0) != KII_ERR_OK ||
            messages != 1 || exits != 1) {
        printf("the push task failed: %d messages, %d exits\n", messages, exits);
        return 1;
    }

    /* tio takes them as well. */
    tio_handler_init(&handler);
    tio_handler_set_http(&handler, &http.base);
    tio_handler_set_mqtt(&handler, &mqtt.base);

    printf("%d request, %d message\n", http.requests, messages);
    return 0;
}
SOURCE
cat > "$work/consumer/CMakeLists.txt" <<SOURCE
cmake_minimum_required(VERSION 3.15)
project(consumer C)
find_package(ebisu $major CONFIG REQUIRED)
if(TARGET ebisu::khc OR TARGET ebisu::kmqtt)
    message(FATAL_ERROR "the package has khc or kmqtt")
endif()
add_executable(consumer main.c)
target_link_libraries(consumer PRIVATE ebisu::tio ebisu::kii)
SOURCE

cmake -S "$work/consumer" -B "$work/consumer/build" -DCMAKE_PREFIX_PATH="$work/prefix" \
    > "$work/consumer.log" || { cat "$work/consumer.log"; exit 1; }
cmake --build "$work/consumer/build" > "$work/consumer-build.log" \
    || { cat "$work/consumer-build.log"; exit 1; }
echo "find_package:"
LD_LIBRARY_PATH="$libdir" "$work/consumer/build/consumer"

# shellcheck disable=SC2046 # the flags are words
cc -std=c99 -Wall -Werror -o "$work/consumer/consumer-pc" "$work/consumer/main.c" \
    $(PKG_CONFIG_PATH="$libdir/pkgconfig" pkg-config --cflags --libs ebisu-tio)
echo "pkg-config:"
LD_LIBRARY_PATH="$libdir" "$work/consumer/consumer-pc"

# The ports' sockets are the application's to use too, for connections of its
# own: they are installed, need neither client, and connect without them.
for lib in "$libdir"/libebisu_posix.a "$libdir"/libebisu_openssl.a; do
    if [ ! -f "$lib" ]; then
        echo "$(basename "$lib") isn't installed" >&2
        exit 1
    fi
    if nm --undefined-only "$lib" | grep -E ' (khc|kmqtt)_'; then
        echo "$(basename "$lib") needs khc's or kmqtt's symbols" >&2
        exit 1
    fi
done

mkdir "$work/sockets"
cat > "$work/sockets/main.c" <<'SOURCE'
/* accept(), close() and the like, which -std=c99 leaves out. */
#define _POSIX_C_SOURCE 200809L

#include <ebisu_openssl.h>
#include <ebisu_posix.h>

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

/* A socket on 127.0.0.1, listening or not, and its port: one that doesn't
   listen holds a port that refuses connections. */
static int bound(int listening, uint16_t* out_port)
{
    struct sockaddr_in addr;
    socklen_t length = sizeof(addr);
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (fd < 0 || bind(fd, (struct sockaddr*)&addr, sizeof(addr)) != 0 ||
            (listening && listen(fd, 1) != 0) ||
            getsockname(fd, (struct sockaddr*)&addr, &length) != 0) {
        return -1;
    }
    *out_port = ntohs(addr.sin_port);
    return fd;
}

int main(void)
{
    uint16_t port = 0;
    uint16_t refusing_port = 0;
    int listener = bound(1, &port);
    int refusing = bound(0, &refusing_port);
    ebisu_posix_tcp_socket_t tcp;
    ebisu_openssl_socket_t tls;
    ebisu_socket_t* s = &tcp.base;
    ebisu_socket_t* t = &tls.base;
    static const char ping[] = "ping";
    char got[4];
    char reply[16];
    size_t total = 0;
    size_t at = 0;
    long detail = 0;
    int peer;

    if (listener < 0 || refusing < 0) {
        printf("no socket to connect to\n");
        return 1;
    }

    /* Plain TCP: a ping the listener answers, then closes. */
    ebisu_posix_tcp_socket_init(&tcp, 5, 5);
    if (s->ops->connect(s, "127.0.0.1", port) != EBISU_SOCK_OK) {
        printf("the TCP socket didn't connect\n");
        return 1;
    }
    while (at < 4) {
        size_t sent = 0;
        if (s->ops->send(s, ping + at, 4 - at, &sent) != EBISU_SOCK_OK) {
            printf("the TCP socket didn't send\n");
            return 1;
        }
        at += sent;
    }
    peer = accept(listener, NULL, NULL);
    for (at = 0; peer >= 0 && at < 4; ) {
        ssize_t n = read(peer, got + at, 4 - at);
        if (n <= 0) {
            break;
        }
        at += (size_t)n;
    }
    if (peer < 0 || at != 4 || memcmp(got, "ping", 4) != 0 || write(peer, "pong", 4) != 4) {
        printf("the listener didn't get the ping\n");
        return 1;
    }
    close(peer);
    for (;;) {
        size_t n = 0;
        if (s->ops->recv(s, reply + total, sizeof(reply) - total, &n) != EBISU_SOCK_OK) {
            printf("the TCP socket didn't receive\n");
            return 1;
        }
        if (n == 0) {
            break;
        }
        total += n;
    }
    s->ops->close(s);
    if (total != 4 || memcmp(reply, "pong", 4) != 0) {
        printf("the TCP socket got %u bytes, not the pong\n", (unsigned)total);
        return 1;
    }

    /* TLS: a port that refuses the connection, as last_error says. */
    ebisu_openssl_socket_init(&tls, 5, 5);
    if (t->ops->connect(t, "127.0.0.1", refusing_port) != EBISU_SOCK_FAIL ||
            t->ops->last_error(t, &detail) != EBISU_SOCK_ERROR_CONNECT ||
            detail != ECONNREFUSED) {
        printf("the TLS socket didn't say the connection was refused\n");
        return 1;
    }
    t->ops->close(t);
    close(refusing);
    close(listener);

    printf("TCP: pong, TLS: refused\n");
    return 0;
}
SOURCE
cat > "$work/sockets/CMakeLists.txt" <<SOURCE
cmake_minimum_required(VERSION 3.15)
project(sockets C)
find_package(ebisu $major CONFIG REQUIRED)
add_executable(sockets main.c)
target_link_libraries(sockets PRIVATE ebisu::posix ebisu::openssl)
SOURCE

cmake -S "$work/sockets" -B "$work/sockets/build" -DCMAKE_PREFIX_PATH="$work/prefix" \
    > "$work/sockets.log" || { cat "$work/sockets.log"; exit 1; }
cmake --build "$work/sockets/build" > "$work/sockets-build.log" \
    || { cat "$work/sockets-build.log"; exit 1; }
echo "sockets, find_package:"
LD_LIBRARY_PATH="$libdir" "$work/sockets/build/sockets"

# shellcheck disable=SC2046 # the flags are words
cc -std=c99 -Wall -Werror -o "$work/sockets/sockets-pc" "$work/sockets/main.c" \
    $(PKG_CONFIG_PATH="$libdir/pkgconfig" pkg-config --cflags --libs ebisu-posix ebisu-openssl)
echo "sockets, pkg-config:"
LD_LIBRARY_PATH="$libdir" "$work/sockets/sockets-pc"
