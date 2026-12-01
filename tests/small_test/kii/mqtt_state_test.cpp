// The MQTT task's states, one at a time, over a socket of the test's own.
#include "catch_amalgamated.hpp"
#include "mqtt_test.h"
#include "kii.h"
#include "kii_mqtt_task.h"
#include "test_http_script.h"
#include "test_task_needs.h"
#include "test_mqtt_ctx.h"

#include <stdint.h>
#include <string.h>
#include <deque>
#include <functional>
#include <initializer_list>
#include <memory>
#include <sstream>
#include <set>
#include <string>
#include <vector>


TEST_CASE( "MQTT state test" ) {
    const size_t kii_buff_size = 1024;
    char kii_buff[kii_buff_size];
    const size_t mqtt_buff_size = 1024;
    char mqtt_buff[mqtt_buff_size];

    kii_t kii;
    kii_init(&kii);
    test_mqtt_ctx::MqttCtx mqtt_ctx;
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    kii_set_site(&kii, "api.kii.com");
    kii_set_app_id(&kii, "dummyAppID");
    kii_set_buff(&kii, kii_buff, kii_buff_size);
    mqtt_ctx.set_buff(mqtt_buff, mqtt_buff_size);
    kii._keep_alive_interval = 300;
    // A receive timeout below the keep-alive, which kmqtt needs to connect.
    mqtt_ctx.set_to_recv(15);

    test_http_script::HttpCtx http_ctx;
    kii_set_http(&kii, http_ctx.http());

    kii_set_system(&kii, test_callbacks::delay_only_system());
    mqtt_ctx.set_system(test_callbacks::delay_only_system());

    test_callbacks::PushCtx push_ctx;
    kii_set_cb_mqtt_message(&kii, test_callbacks::cb_push, &push_ctx);

    mqtt_state_t state;

    _init_mqtt_state(&kii, &state);
    REQUIRE( state.info.task_state == KII_MQTT_ST_INSTALL_PUSH );
    REQUIRE( state.info.error == KII_MQTT_ERR_OK );

    int call_connect = 0;
    http_ctx.on_connect = [=, &call_connect](void* socket_context, const char* host, uint16_t port) {
        ++call_connect;
        REQUIRE( strncmp(host, "api.kii.com", strlen("api.kii.com")) == 0 );
        REQUIRE( strlen(host) == strlen("api.kii.com") );
        REQUIRE( port == 443 );
        return EBISU_SOCK_OK;
    };

    int call_send = 0;
    http_ctx.on_send = [=, &call_send](void* socket_context, const char* buffer, size_t length, size_t* out_sent_length) {
        if (call_send == 0) {
            const char req_line[] = "POST /api/apps/dummyAppID/installations HTTP/1.1\r\n";
            // The request line starts the head, sent whole.
            REQUIRE( length > strlen(req_line) );
            REQUIRE( strncmp(buffer, req_line, strlen(req_line)) == 0 );
        }
        ++call_send;
        *out_sent_length = length;
        return EBISU_SOCK_OK;
    };

    int call_recv = 0;
    std::stringstream ss;
    ss <<
        "HTTP/1.1 201 Created\r\n"
        "Accept-Ranges: bytes\r\n"
        "Access-Control-Allow-Origin: *\r\n"
        "Access-Control-Expose-Headers: Content-Type, Authorization, Content-Length, X-Requested-With, ETag, X-Step-Count, X-Environment-version, X-HTTP-Status-Code\r\n"
        "Age: 0\r\n"
        "Cache-Control: max-age=0, no-cache, no-store\r\n"
        "Content-Type: application/vnd.kii.InstallationCreationResponse+json;charset=UTF-8\r\n"
        "Date: Tue, 04 Dec 2018 06:41:17 GMT\r\n"
        "Location: https://api-jp.kii.com/api/apps/dummyAppID/installations/5t842kt0a4d5bvo3g61i97ft6\r\n"
        "Server: openresty\r\n"
        "X-HTTP-Status-Code: 201\r\n"
        "Content-Length: 116\r\n"
        "Connection: Close\r\n"
        "\r\n"
        "{"
        "  \"installationID\" : \"dummyInstallationID\","
        "  \"installationRegistrationID\" : \"56f6bcf7-3b1e-49c0-b625-64f810fe85a0\""
        "}";
    http_ctx.on_recv = [=, &call_recv, &ss](void* socket_context, char* buffer, size_t length_to_read, size_t* out_actual_length) {
        ++call_recv;
        *out_actual_length = ss.read(buffer, length_to_read).gcount();
        return EBISU_SOCK_OK;
    };

    int call_close = 0;
    http_ctx.on_close = [=, &call_close](void* socket_ctx) {
        ++call_close;
        return EBISU_SOCK_OK;
    };

    _mqtt_state_install_push(&state);
    REQUIRE( state.info.task_state == KII_MQTT_ST_GET_ENDPOINT );
    REQUIRE( state.info.error == KII_MQTT_ERR_OK );
    REQUIRE( strcmp(state.ins_id.id, "dummyInstallationID") == 0 );
    REQUIRE( call_connect == 1 );
    // The head and the body, in one send.
    REQUIRE( call_send == 1 );
    REQUIRE( call_recv >= 1 );
    REQUIRE( call_close == 1 );

    call_connect = 0;
    http_ctx.on_connect = [=, &call_connect](void* socket_context, const char* host, uint16_t port) {
        ++call_connect;
        REQUIRE( strncmp(host, "api.kii.com", strlen("api.kii.com")) == 0 );
        REQUIRE( strlen(host) == strlen("api.kii.com") );
        REQUIRE( port == 443 );
        return EBISU_SOCK_OK;
    };

    call_send = 0;
    http_ctx.on_send = [=, &call_send](void* socket_context, const char* buffer, size_t length, size_t* out_sent_length) {
        if (call_send == 0) {
            const char req_line[] = "GET /api/apps/dummyAppID/installations/dummyInstallationID/mqtt-endpoint HTTP/1.1\r\n";
            // The request line starts the head, sent whole.
            REQUIRE( length > strlen(req_line) );
            REQUIRE( strncmp(buffer, req_line, strlen(req_line)) == 0 );
        }
        ++call_send;
        *out_sent_length = length;
        return EBISU_SOCK_OK;
    };

    call_recv = 0;
    ss.clear();
    ss <<
        "HTTP/1.1 200 OK\r\n"
        "Accept-Ranges: bytes\r\n"
        "Access-Control-Allow-Origin: *\r\n"
        "Access-Control-Expose-Headers: Content-Type, Authorization, Content-Length, X-Requested-With, ETag, X-Step-Count, X-Environment-version, X-HTTP-Status-Code\r\n"
        "Age: 0\r\n"
        "Cache-Control: max-age=0, no-cache, no-store\r\n"
        "Content-Type: application/vnd.kii.MQTTEndpointResponse+json;charset=UTF-8\r\n"
        "Date: Tue, 04 Dec 2018 08:02:07 GMT\r\n"
        "Server: openresty\r\n"
        "X-HTTP-Status-Code: 200\r\n"
        "X-MQTT-TTL: 2147483647\r\n"
        "Content-Length: 273\r\n"
        "Connection: Close\r\n"
        "\r\n"
        "{"
        "  \"installationID\" : \"dummyInstallationID_2\","
        "  \"username\" : \"dummyUser\","
        "  \"password\" : \"dummyPassword\","
        "  \"mqttTopic\" : \"dummyTopic\","
        "  \"host\" : \"jp-mqtt-dummy.kii.com\","
        "  \"portTCP\" : 1883,"
        "  \"portSSL\" : 8883,"
        "  \"portWS\" : 12470,"
        "  \"portWSS\" : 12473,"
        "  \"X-MQTT-TTL\" : 2147483647"
        "}";
    http_ctx.on_recv = [=, &call_recv, &ss](void* socket_context, char* buffer, size_t length_to_read, size_t* out_actual_length) {
        ++call_recv;
        *out_actual_length = ss.read(buffer, length_to_read).gcount();
        return EBISU_SOCK_OK;
    };

    call_close = 0;
    http_ctx.on_close = [=, &call_close](void* socket_ctx) {
        ++call_close;
        return EBISU_SOCK_OK;
    };

    _mqtt_state_get_endpoint(&state);
    REQUIRE( state.info.task_state == KII_MQTT_ST_SOCK_CONNECT );
    REQUIRE( state.info.error == KII_MQTT_ERR_OK );
    REQUIRE( strcmp(state.endpoint.username, "dummyUser") == 0 );
    REQUIRE( strcmp(state.endpoint.password, "dummyPassword") == 0 );
    REQUIRE( strcmp(state.endpoint.topic, "dummyTopic") == 0 );
    REQUIRE( strcmp(state.endpoint.host, "jp-mqtt-dummy.kii.com") == 0 );
    REQUIRE( state.endpoint.port_tcp == 1883 );
    REQUIRE( state.endpoint.port_ssl == 8883 );
    REQUIRE( state.endpoint.ttl == 2147483647 );
    REQUIRE( call_connect == 1 );
    // The head and the body, in one send.
    REQUIRE( call_send == 1 );
    REQUIRE( call_recv >= 1 );
    REQUIRE( call_close == 1 );

    // Connecting, CONNECT and CONNACK are one step, the MQTT client's
    // connect.
    call_connect = 0;
    mqtt_ctx.on_connect = [=, &call_connect](void* socket_context, const char* host, uint16_t port) {
        const char* exp_host = "jp-mqtt-dummy.kii.com";
        ++call_connect;
        REQUIRE( strlen(host) == strlen(exp_host) );
        REQUIRE( strncmp(host, exp_host, strlen(exp_host)) == 0 );
        REQUIRE( port == 8883 );
        return EBISU_SOCK_OK;
    };
    call_send = 0;
    mqtt_ctx.on_send = [=, &call_send](void* socket_context, const char* buffer, size_t length, size_t* out_sent_length) {
        if (call_send == 0) {
            const char expect[] = {
                0x10, 0x30, // remaining_size = 48
                0x00, 0x04, 'M', 'Q', 'T', 'T', 0x04, (char)0xc2,
                0x01, 0x2c, // _keep_alive_interval = 300
                0x00, 0x0a, 'd', 'u', 'm', 'm', 'y', 'T', 'o', 'p', 'i', 'c',
                0x00, 0x09, 'd', 'u', 'm', 'm', 'y', 'U', 's', 'e', 'r',
                0x00, 0x0d, 'd', 'u', 'm', 'm', 'y', 'P', 'a', 's', 's', 'w', 'o', 'r', 'd'
            };
            REQUIRE( length == sizeof(expect) );
            REQUIRE( memcmp(buffer, expect, length) == 0 );
        }
        ++call_send;
        *out_sent_length = length;
        return EBISU_SOCK_OK;
    };
    serve_reads(mqtt_ctx, {
        { 1, bytes({ 0x20 }) }, // fixed header - control packet type(2)
        { 1, bytes({ 0x02 }) }, // fixed header - remaining length (= 2)
        { 2, bytes({ 0x00, 0x00 }) }, // variable header (2 bytes)
    }, &call_recv);
    int call_mqtt_close = 0;
    mqtt_ctx.on_close = [&call_mqtt_close](void*) {
        ++call_mqtt_close;
        return EBISU_SOCK_OK;
    };

    _mqtt_state_sock_connect(&state);
    REQUIRE( state.info.task_state == KII_MQTT_ST_RECV_SUBACK );
    REQUIRE( state.info.error == KII_MQTT_ERR_OK );
    REQUIRE( call_connect == 1 );
    REQUIRE( call_send == 1 );
    REQUIRE( call_recv == 3 );

    // SUBSCRIBE and SUBACK, the client's subscribe.
    call_send = 0;
    mqtt_ctx.on_send = [=, &call_send](void* socket_context, const char* buffer, size_t length, size_t* out_sent_length) {
        if (call_send == 0) {
            const char expect[] = {
                (char)0x82, 0x0f, // remaining_size = 15
                0x00, 0x01, // packet identifier
                0x00, 0x0a, 'd', 'u', 'm', 'm', 'y', 'T', 'o', 'p', 'i', 'c',
                0x00 // QOS0
            };
            REQUIRE( length == sizeof(expect) );
            REQUIRE( memcmp(buffer, expect, length) == 0 );
        }
        ++call_send;
        *out_sent_length = length;
        return EBISU_SOCK_OK;
    };
    serve_reads(mqtt_ctx, {
        { 1, bytes({ 0x90 }) }, // fixed header - control packet type(9)
        { 1, bytes({ 0x03 }) }, // fixed header - remaining length (= 3)
        { 3, bytes({ 0x00, 0x01, 0x00 }) }, // variable header (3 bytes): identifier MSB, identifier LSB, payload(return code: Success - Maximum QOS 0)
    }, &call_recv);

    _mqtt_state_recv_suback(&state);
    REQUIRE( state.info.task_state == KII_MQTT_ST_RECV_READY );
    REQUIRE( state.info.error == KII_MQTT_ERR_OK );
    REQUIRE( call_send == 1 );
    REQUIRE( call_recv == 3 );

    // A message: its fixed header and the rest of it are read in one step,
    // the client's wait.
    std::string push_message =
        "{"
        "  \"schema\" : \"\","
        "  \"schemaVersion\" : 0,"
        "  \"target\" : \"dummyTarget\","
        "  \"issuer\" : \"dummyUser\","
        "  \"actions\" : ["
        "    {"
        "      \"AirconAlias\" : ["
        "        {"
        "          \"power\" : true"
        "        },"
        "        {"
        "          \"setPresetTemperature\" : 20"
        "        }"
        "      ]"
        "    }"
        "  ],"
        "  \"title\" : \"dummyTitle\","
        "  \"description\" : \"\""
        "}";
    const std::string message_rest = std::string("\x00\x0a", 2) + "dummyTopic" + push_message;
    REQUIRE( message_rest.size() == 306 );
    serve_reads(mqtt_ctx, {
        { 1, bytes({ 0x30 }) }, // fixed header - Publish
        { 1, bytes({ 0xb2 }) }, // fixed header - remaining length[0] (= 306)
        { 1, bytes({ 0x02 }) }, // fixed header - remaining length[1] (= 306)
        { 306, message_rest }, // the rest of it, asked for whole
    }, &call_recv);

    bool call_push = false;
    push_ctx.on_push = [=, &call_push](const kii_mqtt_message_t* message) {
        call_push = true;
        REQUIRE( message->payload_length == push_message.length() );
        REQUIRE( strncmp(message->payload, push_message.c_str(), message->payload_length) == 0 );
    };

    _mqtt_state_recv_ready(&state);
    REQUIRE( state.info.task_state == KII_MQTT_ST_RECV_READY );
    REQUIRE( state.info.error == KII_MQTT_ERR_OK );
    REQUIRE( call_recv == 4 );
    REQUIRE( call_push );

    // With the keep-alive over, the wait sends PINGREQ, and returns.
    mqtt_ctx.kmqtt._elapsed_ms = (kii._keep_alive_interval + 1) * 1000;
    call_send = 0;
    mqtt_ctx.on_send = [=, &call_send](void* socket_context, const char* buffer, size_t length, size_t* out_sent_length) {
        if (call_send == 0) {
            REQUIRE( length == 2 );
            REQUIRE( buffer[0] == (char)0xC0 );
            REQUIRE( buffer[1] == 0x00 );
        }
        ++call_send;
        *out_sent_length = length;
        return EBISU_SOCK_OK;
    };
    _mqtt_state_recv_ready(&state);
    REQUIRE( state.info.task_state == KII_MQTT_ST_RECV_READY );
    REQUIRE( state.info.error == KII_MQTT_ERR_OK );
    REQUIRE( call_send == 1 );
    REQUIRE( mqtt_ctx.kmqtt._elapsed_ms < kii._keep_alive_interval * 1000 );

    serve_reads(mqtt_ctx, {
        { 1, bytes({ 0xD0 }) }, // fixed header - PingResp
        { 1, bytes({ 0x00 }) }, // fixed header - remaining length (= 0)
    }, &call_recv);

    _mqtt_state_recv_ready(&state);
    REQUIRE( state.info.task_state == KII_MQTT_ST_RECV_READY );
    REQUIRE( state.info.error == KII_MQTT_ERR_OK );
    REQUIRE( call_recv == 2 );

    // Refused without reading the rest, which a third read would.
    serve_reads(mqtt_ctx, {
        { 1, bytes({ 0xF0 }) }, // fixed header - a reserved type
        { 1, bytes({ 0x04 }) }, // fixed header - remaining length (= 4)
    }, &call_recv);

    // The client closes the connection it refuses the packet on.
    REQUIRE( call_mqtt_close == 0 );
    _mqtt_state_recv_ready(&state);
    REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
    REQUIRE( state.info.error == KII_MQTT_ERR_OK );
    REQUIRE( call_recv == 2 );
    REQUIRE( call_mqtt_close == 1 );
}

// Stands in for a platform socket's recv_timed_out: answers as told, and
// records how often it was asked and with which context.
struct RecvTimedOutMock {
    bool timed_out;
    int calls;
    void* sock_ctx;
};
static RecvTimedOutMock recv_timed_out_mock;

static bool mock_recv_timed_out(void* sock_ctx)
{
    ++recv_timed_out_mock.calls;
    recv_timed_out_mock.sock_ctx = sock_ctx;
    return recv_timed_out_mock.timed_out;
}

TEST_CASE( "MQTT state abnormal tests" ) {
    const size_t kii_buff_size = 1024;
    char kii_buff[kii_buff_size];
    const size_t mqtt_buff_size = 1024;
    char mqtt_buff[mqtt_buff_size];

    kii_t kii;
    kii_init(&kii);
    test_mqtt_ctx::MqttCtx mqtt_ctx;
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    kii_set_site(&kii, "api.kii.com");
    kii_set_app_id(&kii, "dummyAppID");
    kii_set_buff(&kii, kii_buff, kii_buff_size);
    mqtt_ctx.set_buff(mqtt_buff, mqtt_buff_size);
    kii._keep_alive_interval = 300;
    // A receive timeout below the keep-alive, which kmqtt needs to connect.
    mqtt_ctx.set_to_recv(15);

    test_http_script::HttpCtx http_ctx;
    kii_set_http(&kii, http_ctx.http());

    kii_set_system(&kii, test_callbacks::delay_only_system());
    mqtt_ctx.set_system(test_callbacks::delay_only_system());

    test_callbacks::PushCtx push_ctx;
    kii_set_cb_mqtt_message(&kii, test_callbacks::cb_push, &push_ctx);

    mqtt_state_t state;

    _init_mqtt_state(&kii, &state);
    REQUIRE( state.info.task_state == KII_MQTT_ST_INSTALL_PUSH );
    REQUIRE( state.info.error == KII_MQTT_ERR_OK );

    recv_timed_out_mock = RecvTimedOutMock();

    SECTION("install push try again") {
        int call_connect = 0;
        http_ctx.on_connect = [=, &call_connect](void* socket_context, const char* host, uint16_t port) {
            ++call_connect;
            REQUIRE( strncmp(host, "api.kii.com", strlen("api.kii.com")) == 0 );
            REQUIRE( strlen(host) == strlen("api.kii.com") );
            REQUIRE( port == 443 );
            return EBISU_SOCK_OK;
        };

        int call_send = 0;
        http_ctx.on_send = [=, &call_send](void* socket_context, const char* buffer, size_t length, size_t* out_sent_length) {
            if (call_send == 0) {
                const char req_line[] = "POST /api/apps/dummyAppID/installations HTTP/1.1\r\n";
                // The request line starts the head, sent whole.
                REQUIRE( length > strlen(req_line) );
                REQUIRE( strncmp(buffer, req_line, strlen(req_line)) == 0 );
            }
            ++call_send;
            *out_sent_length = length;
            return EBISU_SOCK_OK;
        };

        int call_recv = 0;
        std::stringstream ss;
        ss <<
            "HTTP/1.1 429 Too Many Requests\r\n"
            "\r\n";
        http_ctx.on_recv = [=, &call_recv, &ss](void* socket_context, char* buffer, size_t length_to_read, size_t* out_actual_length) {
            ++call_recv;
            *out_actual_length = ss.read(buffer, length_to_read).gcount();
            return EBISU_SOCK_OK;
        };

        int call_close = 0;
        http_ctx.on_close = [=, &call_close](void* socket_ctx) {
            ++call_close;
            return EBISU_SOCK_OK;
        };

        _mqtt_state_install_push(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_INSTALL_PUSH );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_connect == 1 );
        // The head and the body, in one send.
        REQUIRE( call_send == 1 );
        REQUIRE( call_recv == 2 );
        REQUIRE( call_close == 1 );
    }

    SECTION("install push error exit") {
        int call_connect = 0;
        http_ctx.on_connect = [=, &call_connect](void* socket_context, const char* host, uint16_t port) {
            ++call_connect;
            REQUIRE( strncmp(host, "api.kii.com", strlen("api.kii.com")) == 0 );
            REQUIRE( strlen(host) == strlen("api.kii.com") );
            REQUIRE( port == 443 );
            return EBISU_SOCK_OK;
        };

        int call_send = 0;
        http_ctx.on_send = [=, &call_send](void* socket_context, const char* buffer, size_t length, size_t* out_sent_length) {
            if (call_send == 0) {
                const char req_line[] = "POST /api/apps/dummyAppID/installations HTTP/1.1\r\n";
                // The request line starts the head, sent whole.
                REQUIRE( length > strlen(req_line) );
                REQUIRE( strncmp(buffer, req_line, strlen(req_line)) == 0 );
            }
            ++call_send;
            *out_sent_length = length;
            return EBISU_SOCK_OK;
        };

        int call_recv = 0;
        std::stringstream ss;
        ss <<
            "HTTP/1.1 403 Forbidden\r\n"
            "\r\n";
        http_ctx.on_recv = [=, &call_recv, &ss](void* socket_context, char* buffer, size_t length_to_read, size_t* out_actual_length) {
            ++call_recv;
            *out_actual_length = ss.read(buffer, length_to_read).gcount();
            return EBISU_SOCK_OK;
        };

        int call_close = 0;
        http_ctx.on_close = [=, &call_close](void* socket_ctx) {
            ++call_close;
            return EBISU_SOCK_OK;
        };

        _mqtt_state_install_push(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_ERR_EXIT );
        REQUIRE( state.info.error == KII_MQTT_ERR_INSTALLATION );
        REQUIRE( call_connect == 1 );
        // The head and the body, in one send.
        REQUIRE( call_send == 1 );
        REQUIRE( call_recv == 2 );
        REQUIRE( call_close == 1 );
    }

    SECTION("get endpoint try again") {
        int call_connect = 0;
        http_ctx.on_connect = [=, &call_connect](void* socket_context, const char* host, uint16_t port) {
            ++call_connect;
            REQUIRE( strncmp(host, "api.kii.com", strlen("api.kii.com")) == 0 );
            REQUIRE( strlen(host) == strlen("api.kii.com") );
            REQUIRE( port == 443 );
            return EBISU_SOCK_OK;
        };

        int call_send = 0;
        http_ctx.on_send = [=, &call_send](void* socket_context, const char* buffer, size_t length, size_t* out_sent_length) {
            if (call_send == 0) {
                const char req_line[] = "GET /api/apps/dummyAppID/installations/dummyInstallationID/mqtt-endpoint HTTP/1.1\r\n";
                // The request line starts the head, sent whole.
                REQUIRE( length > strlen(req_line) );
                REQUIRE( strncmp(buffer, req_line, strlen(req_line)) == 0 );
            }
            ++call_send;
            *out_sent_length = length;
            return EBISU_SOCK_OK;
        };

        int call_recv = 0;
        std::stringstream ss;
        ss <<
            "HTTP/1.1 429 Too Many Requests\r\n"
            "\r\n";
        http_ctx.on_recv = [=, &call_recv, &ss](void* socket_context, char* buffer, size_t length_to_read, size_t* out_actual_length) {
            ++call_recv;
            *out_actual_length = ss.read(buffer, length_to_read).gcount();
            return EBISU_SOCK_OK;
        };

        int call_close = 0;
        http_ctx.on_close = [=, &call_close](void* socket_ctx) {
            ++call_close;
            return EBISU_SOCK_OK;
        };

        state.info.task_state = KII_MQTT_ST_GET_ENDPOINT;
        strcpy(state.ins_id.id, "dummyInstallationID");
        _mqtt_state_get_endpoint(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_GET_ENDPOINT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_connect == 1 );
        // The head and the body, in one send.
        REQUIRE( call_send == 1 );
        REQUIRE( call_recv == 2 );
        REQUIRE( call_close == 1 );
    }

    SECTION("get endpoint error exit") {
        int call_connect = 0;
        http_ctx.on_connect = [=, &call_connect](void* socket_context, const char* host, uint16_t port) {
            ++call_connect;
            REQUIRE( strncmp(host, "api.kii.com", strlen("api.kii.com")) == 0 );
            REQUIRE( strlen(host) == strlen("api.kii.com") );
            REQUIRE( port == 443 );
            return EBISU_SOCK_OK;
        };

        int call_send = 0;
        http_ctx.on_send = [=, &call_send](void* socket_context, const char* buffer, size_t length, size_t* out_sent_length) {
            if (call_send == 0) {
                const char req_line[] = "GET /api/apps/dummyAppID/installations/dummyInstallationID/mqtt-endpoint HTTP/1.1\r\n";
                // The request line starts the head, sent whole.
                REQUIRE( length > strlen(req_line) );
                REQUIRE( strncmp(buffer, req_line, strlen(req_line)) == 0 );
            }
            ++call_send;
            *out_sent_length = length;
            return EBISU_SOCK_OK;
        };

        int call_recv = 0;
        std::stringstream ss;
        ss <<
            "HTTP/1.1 403 Forbidden\r\n"
            "\r\n";
        http_ctx.on_recv = [=, &call_recv, &ss](void* socket_context, char* buffer, size_t length_to_read, size_t* out_actual_length) {
            ++call_recv;
            *out_actual_length = ss.read(buffer, length_to_read).gcount();
            return EBISU_SOCK_OK;
        };

        int call_close = 0;
        http_ctx.on_close = [=, &call_close](void* socket_ctx) {
            ++call_close;
            return EBISU_SOCK_OK;
        };

        state.info.task_state = KII_MQTT_ST_GET_ENDPOINT;
        strcpy(state.ins_id.id, "dummyInstallationID");
        _mqtt_state_get_endpoint(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_ERR_EXIT );
        REQUIRE( state.info.error == KII_MQTT_ERR_GET_ENDPOINT );
        REQUIRE( call_connect == 1 );
        // The head and the body, in one send.
        REQUIRE( call_send == 1 );
        REQUIRE( call_recv == 2 );
        REQUIRE( call_close == 1 );
    }

    SECTION("a failure on the network is tried again") {
        enum FailAt { CONNECT, SEND, RECV };
        const FailAt fail_ats[] = { CONNECT, SEND, RECV };
        const kii_mqtt_task_state_t task_states[] = {
            KII_MQTT_ST_INSTALL_PUSH, KII_MQTT_ST_GET_ENDPOINT
        };
        for (FailAt fail_at : fail_ats) {
            for (kii_mqtt_task_state_t task_state : task_states) {
                INFO("fail at " << fail_at << ", state " << task_state);
                http_ctx.on_connect = [=](void* socket_context, const char* host, uint16_t port) {
                    return fail_at == CONNECT ? EBISU_SOCK_FAIL : EBISU_SOCK_OK;
                };
                http_ctx.on_send = [=](void* socket_context, const char* buffer, size_t length, size_t* out_sent_length) {
                    *out_sent_length = length;
                    return fail_at == SEND ? EBISU_SOCK_FAIL : EBISU_SOCK_OK;
                };
                http_ctx.on_recv = [=](void* socket_context, char* buffer, size_t length_to_read, size_t* out_actual_length) {
                    *out_actual_length = 0;
                    return EBISU_SOCK_FAIL;
                };
                http_ctx.on_close = [=](void* socket_ctx) {
                    return EBISU_SOCK_OK;
                };

                state.info.task_state = task_state;
                strcpy(state.ins_id.id, "dummyInstallationID");
                if (task_state == KII_MQTT_ST_INSTALL_PUSH) {
                    _mqtt_state_install_push(&state);
                } else {
                    _mqtt_state_get_endpoint(&state);
                }
                CHECK( state.info.task_state == task_state );
                CHECK( state.info.error == KII_MQTT_ERR_OK );
            }
        }
    }

    SECTION("sock connect got EBISU_SOCK_AGAIN") {
        int call_connect = 0;
        mqtt_ctx.on_connect = [=, &call_connect](void* socket_context, const char* host, uint16_t port) {
            const char* exp_host = "jp-mqtt-dummy.kii.com";
            ++call_connect;
            REQUIRE( strlen(host) == strlen(exp_host) );
            REQUIRE( strncmp(host, exp_host, strlen(exp_host)) == 0 );
            REQUIRE( port == 8883 );
            return EBISU_SOCK_AGAIN;
        };

        state.info.task_state = KII_MQTT_ST_SOCK_CONNECT;
        state.endpoint.port_ssl = 8883;
        state.endpoint.port_tcp = 1883;
        strcpy(state.endpoint.host, "jp-mqtt-dummy.kii.com");
        _mqtt_state_sock_connect(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_SOCK_CONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_connect == 1 );
    }

    SECTION("sock connect got EBISU_SOCK_FAIL") {
        int call_connect = 0;
        mqtt_ctx.on_connect = [=, &call_connect](void* socket_context, const char* host, uint16_t port) {
            const char* exp_host = "jp-mqtt-dummy.kii.com";
            ++call_connect;
            REQUIRE( strlen(host) == strlen(exp_host) );
            REQUIRE( strncmp(host, exp_host, strlen(exp_host)) == 0 );
            REQUIRE( port == 8883 );
            return EBISU_SOCK_FAIL;
        };

        state.info.task_state = KII_MQTT_ST_SOCK_CONNECT;
        state.endpoint.port_ssl = 8883;
        state.endpoint.port_tcp = 1883;
        strcpy(state.endpoint.host, "jp-mqtt-dummy.kii.com");
        _mqtt_state_sock_connect(&state);
        // Note: retry connect when connect callback return fail.
        REQUIRE( state.info.task_state == KII_MQTT_ST_SOCK_CONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_connect == 1 );
    }

    SECTION("connect, sending CONNECT: no buffer") {
        mqtt_ctx.set_buff(NULL, 0);
        ready_to_connect(&state, mqtt_ctx);
        _mqtt_state_sock_connect(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_ERR_EXIT );
        REQUIRE( state.info.error == KII_MQTT_ERR_INSUFFICIENT_BUFF );
    }

    SECTION("connect, sending CONNECT: small buffer") {
        char sbuff[27];
        mqtt_ctx.set_buff(sbuff, 27);
        ready_to_connect(&state, mqtt_ctx);
        _mqtt_state_sock_connect(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_ERR_EXIT );
        REQUIRE( state.info.error == KII_MQTT_ERR_INSUFFICIENT_BUFF );
    }

    SECTION("connect, sending CONNECT: got EBISU_SOCK_AGAIN") {
        int call_send = 0;
        mqtt_ctx.on_send = [=, &call_send](void* socket_context, const char* buffer, size_t length, size_t* out_sent_length) {
            ++call_send;
            return EBISU_SOCK_AGAIN;
        };

        ready_to_connect(&state, mqtt_ctx);
        _mqtt_state_sock_connect(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_send == 1 );
    }

    SECTION("connect, sending CONNECT: got EBISU_SOCK_FAIL") {
        int call_send = 0;
        mqtt_ctx.on_send = [=, &call_send](void* socket_context, const char* buffer, size_t length, size_t* out_sent_length) {
            ++call_send;
            return EBISU_SOCK_FAIL;
        };

        ready_to_connect(&state, mqtt_ctx);
        _mqtt_state_sock_connect(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_send == 1 );
    }

    SECTION("connect, receiving CONNACK: got EBISU_SOCK_AGAIN 1") {
        int call_recv = 0;
        serve_reads(mqtt_ctx, {
            { EBISU_SOCK_AGAIN }, // fixed header - control packet type(2)
        }, &call_recv);

        ready_to_connect(&state, mqtt_ctx);
        _mqtt_state_sock_connect(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_recv == 0 );
    }

    SECTION("connect, receiving CONNACK: got EBISU_SOCK_FAIL 1") {
        int call_recv = 0;
        serve_reads(mqtt_ctx, {
            { EBISU_SOCK_FAIL }, // fixed header - control packet type(2)
        }, &call_recv);

        ready_to_connect(&state, mqtt_ctx);
        _mqtt_state_sock_connect(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_recv == 0 );
    }

    SECTION("connect, receiving CONNACK: got EBISU_SOCK_AGAIN 2") {
        int call_recv = 0;
        serve_reads(mqtt_ctx, {
            { 1, bytes({ 0x20 }) }, // fixed header - control packet type(2)
            { EBISU_SOCK_AGAIN }, // fixed header - remaining length (= 2)
        }, &call_recv);

        ready_to_connect(&state, mqtt_ctx);
        _mqtt_state_sock_connect(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_recv == 1 );
    }

    SECTION("connect, receiving CONNACK: got EBISU_SOCK_FAIL 2") {
        int call_recv = 0;
        serve_reads(mqtt_ctx, {
            { 1, bytes({ 0x20 }) }, // fixed header - control packet type(2)
            { EBISU_SOCK_FAIL }, // fixed header - remaining length (= 2)
        }, &call_recv);

        ready_to_connect(&state, mqtt_ctx);
        _mqtt_state_sock_connect(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_recv == 1 );
    }

    SECTION("connect, receiving CONNACK: got EBISU_SOCK_AGAIN 3") {
        int call_recv = 0;
        serve_reads(mqtt_ctx, {
            { 1, bytes({ 0x20 }) }, // fixed header - control packet type(2)
            { 1, bytes({ 0x02 }) }, // fixed header - remaining length (= 2)
            { EBISU_SOCK_AGAIN }, // variable header (2 bytes)
        }, &call_recv);

        ready_to_connect(&state, mqtt_ctx);
        _mqtt_state_sock_connect(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_recv == 2 );
    }

    SECTION("connect, receiving CONNACK: got EBISU_SOCK_FAIL 3") {
        int call_recv = 0;
        serve_reads(mqtt_ctx, {
            { 1, bytes({ 0x20 }) }, // fixed header - control packet type(2)
            { 1, bytes({ 0x02 }) }, // fixed header - remaining length (= 2)
            { EBISU_SOCK_FAIL }, // variable header (2 bytes)
        }, &call_recv);

        ready_to_connect(&state, mqtt_ctx);
        _mqtt_state_sock_connect(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_recv == 2 );
    }

    SECTION("connect, receiving CONNACK: no CONNACK type") {
        int call_recv = 0;
        serve_reads(mqtt_ctx, {
            { 1, bytes({ 0x90 }) }, // fixed header - control packet type(2): type SUBACK
            { 1, bytes({ 0x02 }) }, // fixed header - remaining length (= 2)
        }, &call_recv);

        ready_to_connect(&state, mqtt_ctx);
        _mqtt_state_sock_connect(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_recv == 2 );
    }

    SECTION("connect, receiving CONNACK: receive Failure.") {
        int call_recv = 0;
        serve_reads(mqtt_ctx, {
            { 1, bytes({ 0x20 }) }, // fixed header - control packet type(2)
            { 1, bytes({ 0x02 }) }, // fixed header - remaining length (= 2)
            { 2, bytes({ 0x00, 0x01 }) }, // variable header (2 bytes): return code(Connection Refused)
        }, &call_recv);

        ready_to_connect(&state, mqtt_ctx);
        _mqtt_state_sock_connect(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_recv == 3 );
    }

    // Return codes 4 and 5 refuse the credentials GET_ENDPOINT fetched.
    // RECONNECT would present the same ones again and be refused forever.
    SECTION("connect, receiving CONNACK: bad user name or password gets a new endpoint") {
        int call_recv = 0;
        serve_reads(mqtt_ctx, {
            { 1, bytes({ 0x20 }) }, // fixed header - control packet type(2)
            { 1, bytes({ 0x02 }) }, // fixed header - remaining length (= 2)
            { 2, bytes({ 0x00, 0x04 }) }, // variable header (2 bytes): return code(Bad user name or password)
        }, &call_recv);
        int call_close = 0;
        mqtt_ctx.on_close = [=, &call_close](void* socket_ctx) {
            ++call_close;
            return EBISU_SOCK_OK;
        };

        ready_to_connect(&state, mqtt_ctx);
        _mqtt_state_sock_connect(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_GET_ENDPOINT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_recv == 3 );
        REQUIRE( call_close == 1 );
        // After a wait, as after any attempt that failed, so that credentials
        // refused each time aren't fetched again and again.
        REQUIRE( state.wait_left_ms > 0 );
    }

    SECTION("connect, receiving CONNACK: not authorized gets a new endpoint") {
        int call_recv = 0;
        serve_reads(mqtt_ctx, {
            { 1, bytes({ 0x20 }) }, // fixed header - control packet type(2)
            { 1, bytes({ 0x02 }) }, // fixed header - remaining length (= 2)
            { 2, bytes({ 0x00, 0x05 }) }, // variable header (2 bytes): return code(Not authorized)
        }, &call_recv);
        int call_close = 0;
        mqtt_ctx.on_close = [=, &call_close](void* socket_ctx) {
            ++call_close;
            return EBISU_SOCK_OK;
        };

        ready_to_connect(&state, mqtt_ctx);
        _mqtt_state_sock_connect(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_GET_ENDPOINT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_recv == 3 );
        REQUIRE( call_close == 1 );
        // After a wait, as after any attempt that failed, so that credentials
        // refused each time aren't fetched again and again.
        REQUIRE( state.wait_left_ms > 0 );
    }

    // Any other refusal says nothing against the credentials, so they are
    // kept and the task reconnects. The client's connect closes the socket
    // of a connection it was refused, whatever the refusal.
    SECTION("connect, receiving CONNACK: server unavailable reconnects") {
        int call_recv = 0;
        serve_reads(mqtt_ctx, {
            { 1, bytes({ 0x20 }) }, // fixed header - control packet type(2)
            { 1, bytes({ 0x02 }) }, // fixed header - remaining length (= 2)
            { 2, bytes({ 0x00, 0x03 }) }, // variable header (2 bytes): return code(Server unavailable)
        }, &call_recv);
        int call_close = 0;
        mqtt_ctx.on_close = [=, &call_close](void* socket_ctx) {
            ++call_close;
            return EBISU_SOCK_OK;
        };

        ready_to_connect(&state, mqtt_ctx);
        _mqtt_state_sock_connect(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_recv == 3 );
        REQUIRE( call_close == 1 );
    }

    SECTION("subscribe, sending SUBSCRIBE: got EBISU_SOCK_AGAIN") {
        int call_send = 0;
        mqtt_ctx.on_send = [=, &call_send](void* socket_context, const char* buffer, size_t length, size_t* out_sent_length) {
            ++call_send;
            return EBISU_SOCK_AGAIN;
        };

        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_SUBACK);
        _mqtt_state_recv_suback(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_send == 1 );
    }

    SECTION("subscribe, sending SUBSCRIBE: got EBISU_SOCK_FAIL") {
        int call_send = 0;
        mqtt_ctx.on_send = [=, &call_send](void* socket_context, const char* buffer, size_t length, size_t* out_sent_length) {
            ++call_send;
            return EBISU_SOCK_FAIL;
        };

        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_SUBACK);
        _mqtt_state_recv_suback(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_send == 1 );
    }

    SECTION("subscribe, receiving SUBACK: got EBISU_SOCK_AGAIN 1") {
        int call_recv = 0;
        serve_reads(mqtt_ctx, {
            { EBISU_SOCK_AGAIN }, // fixed header - control packet type(9)
        }, &call_recv);

        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_SUBACK);
        _mqtt_state_recv_suback(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_recv == 0 );
    }

    SECTION("subscribe, receiving SUBACK: got EBISU_SOCK_FAIL 1") {
        int call_recv = 0;
        serve_reads(mqtt_ctx, {
            { EBISU_SOCK_FAIL }, // fixed header - control packet type(9)
        }, &call_recv);

        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_SUBACK);
        _mqtt_state_recv_suback(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_recv == 0 );
    }

    SECTION("subscribe, receiving SUBACK: got EBISU_SOCK_AGAIN 2") {
        int call_recv = 0;
        serve_reads(mqtt_ctx, {
            { 1, bytes({ 0x90 }) }, // fixed header - control packet type(9)
            { EBISU_SOCK_AGAIN }, // fixed header - remaining length (= 3)
        }, &call_recv);

        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_SUBACK);
        _mqtt_state_recv_suback(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_recv == 1 );
    }

    SECTION("subscribe, receiving SUBACK: got EBISU_SOCK_FAIL 2") {
        int call_recv = 0;
        serve_reads(mqtt_ctx, {
            { 1, bytes({ 0x90 }) }, // fixed header - control packet type(9)
            { EBISU_SOCK_FAIL }, // fixed header - remaining length (= 3)
        }, &call_recv);

        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_SUBACK);
        _mqtt_state_recv_suback(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_recv == 1 );
    }

    SECTION("subscribe, receiving SUBACK: got EBISU_SOCK_AGAIN 3") {
        int call_recv = 0;
        serve_reads(mqtt_ctx, {
            { 1, bytes({ 0x90 }) }, // fixed header - control packet type(9)
            { 1, bytes({ 0x03 }) }, // fixed header - remaining length (= 3)
            { EBISU_SOCK_AGAIN }, // variable header (3 bytes)
        }, &call_recv);

        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_SUBACK);
        _mqtt_state_recv_suback(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_recv == 2 );
    }

    SECTION("subscribe, receiving SUBACK: got EBISU_SOCK_FAIL 3") {
        int call_recv = 0;
        serve_reads(mqtt_ctx, {
            { 1, bytes({ 0x90 }) }, // fixed header - control packet type(9)
            { 1, bytes({ 0x03 }) }, // fixed header - remaining length (= 3)
            { EBISU_SOCK_FAIL }, // variable header (3 bytes)
        }, &call_recv);

        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_SUBACK);
        _mqtt_state_recv_suback(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_recv == 2 );
    }

    SECTION("subscribe, receiving SUBACK: no SUBACK type") {
        int call_recv = 0;
        serve_reads(mqtt_ctx, {
            { 1, bytes({ 0x20 }) }, // fixed header - control packet type(9): CONNACK
            { 1, bytes({ 0x03 }) }, // fixed header - remaining length (= 3)
        }, &call_recv);

        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_SUBACK);
        _mqtt_state_recv_suback(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_recv == 2 );
    }

    SECTION("subscribe, receiving SUBACK: receive Failure") {
        int call_recv = 0;
        serve_reads(mqtt_ctx, {
            { 1, bytes({ 0x90 }) }, // fixed header - control packet type(9)
            { 1, bytes({ 0x03 }) }, // fixed header - remaining length (= 3)
            { 3, bytes({ 0x00, 0x01, 0x80 }) }, // variable header (3 bytes): identifier MSB, identifier LSB, payload(return code: Failure)
        }, &call_recv);

        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_SUBACK);
        _mqtt_state_recv_suback(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_recv == 3 );
    }

    SECTION("wait: got EBISU_SOCK_AGAIN 1") {
        int call_recv = 0;
        serve_reads(mqtt_ctx, {
            { EBISU_SOCK_AGAIN }, // fixed header - Publish
        }, &call_recv);

        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        _mqtt_state_recv_ready(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECV_READY );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_recv == 0 );
    }

    // With a socket that has no recv_timed_out, a receive
    // that fails before any of a packet has arrived is taken for the receive
    // timeout running out, as it always was.
    SECTION("wait: got EBISU_SOCK_FAIL 1") {
        int call_recv = 0;
        serve_reads(mqtt_ctx, {
            { EBISU_SOCK_FAIL }, // fixed header - Publish
        }, &call_recv);

        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        _mqtt_state_recv_ready(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECV_READY );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_recv == 0 );
    }

    // In this section and the next, part of the fixed header has been read.
    // Waiting on used to take the rest of the packet for the next one's fixed
    // header.
    SECTION("wait: got EBISU_SOCK_AGAIN 2") {
        int call_recv = 0;
        serve_reads(mqtt_ctx, {
            { 1, bytes({ 0x30 }) }, // fixed header - Publish
            { EBISU_SOCK_AGAIN }, // fixed header - remaining length[0]
        }, &call_recv);

        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        _mqtt_state_recv_ready(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_recv == 1 );
    }

    SECTION("wait: got EBISU_SOCK_FAIL 2") {
        int call_recv = 0;
        serve_reads(mqtt_ctx, {
            { 1, bytes({ 0x30 }) }, // fixed header - Publish
            { EBISU_SOCK_FAIL }, // fixed header - remaining length[0]
        }, &call_recv);

        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        _mqtt_state_recv_ready(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_recv == 1 );
    }

    // The recv callback reports a receive timeout and a lost connection alike
    // as EBISU_SOCK_FAIL. Without the timed-out callback, recv ready can only
    // take it for a timeout, so with keep-alive 0, which sends no PINGREQ to
    // find out, it waits on a lost connection forever.
    SECTION("wait: without the timed-out callback waits on a failed receive, even with keep-alive 0") {
        int call_recv = 0;
        mqtt_ctx.on_recv = [&call_recv](void* socket_context, char* buffer, size_t length_to_read, size_t* out_actual_length) {
            ++call_recv;
            return EBISU_SOCK_FAIL;
        };

        kii._keep_alive_interval = 0;
        mqtt_ctx.set_to_recv(15);
        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        mqtt_ctx.kmqtt._elapsed_ms = 1000;
        _mqtt_state_recv_ready(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECV_READY );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( mqtt_ctx.kmqtt._elapsed_ms == 1000 + 15000 + 1000 );
        REQUIRE( call_recv == 1 );
    }

    SECTION("wait: waits on when the timed-out callback says the receive timed out") {
        int call_recv = 0;
        mqtt_ctx.on_recv = [&call_recv](void* socket_context, char* buffer, size_t length_to_read, size_t* out_actual_length) {
            ++call_recv;
            return EBISU_SOCK_FAIL;
        };
        mqtt_ctx.on_recv_timed_out = [](void* sock_ctx) {
            return mock_recv_timed_out(sock_ctx) == true;
        };
        recv_timed_out_mock.timed_out = true;

        mqtt_ctx.set_to_recv(15);
        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        mqtt_ctx.kmqtt._elapsed_ms = 1000;
        _mqtt_state_recv_ready(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECV_READY );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( mqtt_ctx.kmqtt._elapsed_ms == 1000 + 15000 + 1000 );
        REQUIRE( call_recv == 1 );
        REQUIRE( recv_timed_out_mock.calls == 1 );
    }

    SECTION("wait: reconnects when the timed-out callback says the receive did not time out") {
        int call_recv = 0;
        mqtt_ctx.on_recv = [&call_recv](void* socket_context, char* buffer, size_t length_to_read, size_t* out_actual_length) {
            ++call_recv;
            return EBISU_SOCK_FAIL;
        };
        mqtt_ctx.on_recv_timed_out = [](void* sock_ctx) {
            return mock_recv_timed_out(sock_ctx) == true;
        };
        recv_timed_out_mock.timed_out = false;

        // With keep-alive 0 this is the only way the loss is noticed.
        for (unsigned int keep_alive : { 300u, 0u }) {
            INFO("keep-alive " << keep_alive);
            kii._keep_alive_interval = keep_alive;
            call_recv = 0;
            recv_timed_out_mock.calls = 0;
            as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
            mqtt_ctx.kmqtt._elapsed_ms = 1000;
            _mqtt_state_recv_ready(&state);
            CHECK( state.info.task_state == KII_MQTT_ST_RECONNECT );
            CHECK( state.info.error == KII_MQTT_ERR_OK );
            CHECK( mqtt_ctx.kmqtt._elapsed_ms == 0 );
            CHECK( call_recv == 1 );
            CHECK( recv_timed_out_mock.calls == 1 );
        }
    }

    SECTION("wait: asks the timed-out callback with the context it was given") {
        mqtt_ctx.on_recv = [](void* socket_context, char* buffer, size_t length_to_read, size_t* out_actual_length) {
            return EBISU_SOCK_FAIL;
        };
        mqtt_ctx.on_recv_timed_out = [](void* sock_ctx) {
            return mock_recv_timed_out(sock_ctx) == true;
        };
        recv_timed_out_mock.timed_out = true;

        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        _mqtt_state_recv_ready(&state);
        REQUIRE( recv_timed_out_mock.calls == 1 );
        REQUIRE( recv_timed_out_mock.sock_ctx == &mqtt_ctx );
    }

    // khc reads the HTTP socket and has no use for it.
    SECTION("the timed-out callback is not asked about the HTTP socket") {
        http_ctx.on_connect = [](void* socket_context, const char* host, unsigned int port) {
            return EBISU_SOCK_OK;
        };
        http_ctx.on_send = [](void* socket_context, const char* buffer, size_t length, size_t* out_sent_length) {
            *out_sent_length = length;
            return EBISU_SOCK_OK;
        };
        int call_recv = 0;
        http_ctx.on_recv = [&call_recv](void* socket_context, char* buffer, size_t length_to_read, size_t* out_actual_length) {
            ++call_recv;
            return EBISU_SOCK_FAIL;
        };
        http_ctx.on_close = [](void* socket_context) {
            return EBISU_SOCK_OK;
        };
        mqtt_ctx.on_recv_timed_out = [](void* sock_ctx) {
            return mock_recv_timed_out(sock_ctx) == true;
        };

        _mqtt_state_install_push(&state);
        REQUIRE( call_recv == 1 );
        REQUIRE( recv_timed_out_mock.calls == 0 );
    }

    // Waiting for CONNACK, as for SUBACK, a receive that fails or times out
    // means the broker did not answer, and either way the task reconnects.
    SECTION("connect, receiving CONNACK: reconnects on a failed receive without asking the timed-out callback") {
        int call_recv = 0;
        mqtt_ctx.on_recv = [&call_recv](void* socket_context, char* buffer, size_t length_to_read, size_t* out_actual_length) {
            ++call_recv;
            return EBISU_SOCK_FAIL;
        };
        mqtt_ctx.on_recv_timed_out = [](void* sock_ctx) {
            return mock_recv_timed_out(sock_ctx) == true;
        };
        recv_timed_out_mock.timed_out = true;

        ready_to_connect(&state, mqtt_ctx);
        _mqtt_state_sock_connect(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( call_recv == 1 );
        REQUIRE( recv_timed_out_mock.calls == 0 );
    }

    // Non-blocking sockets are not supported, but EBISU_SOCK_AGAIN says only that
    // nothing has arrived yet, so recv ready waits on as it always did.
    SECTION("wait: waits on EBISU_SOCK_AGAIN without asking the timed-out callback") {
        mqtt_ctx.on_recv = [](void* socket_context, char* buffer, size_t length_to_read, size_t* out_actual_length) {
            return EBISU_SOCK_AGAIN;
        };
        mqtt_ctx.on_recv_timed_out = [](void* sock_ctx) {
            return mock_recv_timed_out(sock_ctx) == true;
        };
        recv_timed_out_mock.timed_out = false;

        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        _mqtt_state_recv_ready(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECV_READY );
        REQUIRE( recv_timed_out_mock.calls == 0 );
    }

    // Once part of a packet has been read, the next read would start inside
    // it, so the task reconnects whether the receive timed out or not.
    SECTION("wait: reconnects without asking the timed-out callback when the fixed header is cut off") {
        const ebisu_sock_code_t codes[] = { EBISU_SOCK_FAIL, EBISU_SOCK_AGAIN };
        for (ebisu_sock_code_t code : codes) {
            INFO("recv returns " << code << " for the remaining length");
            int call_recv = 0;
            mqtt_ctx.on_recv = [code, &call_recv](void* socket_context, char* buffer, size_t length_to_read, size_t* out_actual_length) {
                if (call_recv++ == 0) { // fixed header - PUBLISH
                    buffer[0] = 0x30;
                    *out_actual_length = 1;
                    return EBISU_SOCK_OK;
                }
                return code;
            };
            mqtt_ctx.on_recv_timed_out = [](void* sock_ctx) {
                return mock_recv_timed_out(sock_ctx) == true;
            };
            recv_timed_out_mock.timed_out = true;
            recv_timed_out_mock.calls = 0;

            as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
            mqtt_ctx.kmqtt._elapsed_ms = 1000;
            _mqtt_state_recv_ready(&state);
            CHECK( state.info.task_state == KII_MQTT_ST_RECONNECT );
            CHECK( state.info.error == KII_MQTT_ERR_OK );
            CHECK( mqtt_ctx.kmqtt._elapsed_ms == 0 );
            CHECK( call_recv == 2 );
            CHECK( recv_timed_out_mock.calls == 0 );
        }
    }

    // The end of the stream is no failure the callback could call a timeout.
    SECTION("wait: reconnects at the end of the stream without asking the timed-out callback") {
        int call_recv = 0;
        recv_then_end_of_stream(mqtt_ctx, "", call_recv);
        mqtt_ctx.on_recv_timed_out = [](void* sock_ctx) {
            return mock_recv_timed_out(sock_ctx) == true;
        };
        recv_timed_out_mock.timed_out = true;

        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        mqtt_ctx.kmqtt._elapsed_ms = 1000;
        _mqtt_state_recv_ready(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( mqtt_ctx.kmqtt._elapsed_ms == 0 );
        REQUIRE( recv_timed_out_mock.calls == 0 );
    }

    // The rest of a message too large for the buffer, read and dropped, and
    // of one that fits, read into it, after its fixed header, in one wait.
    SECTION("wait, receiving a message: got EBISU_SOCK_AGAIN discarding it") {
        int call_recv = 0;
        serve_header_then(mqtt_ctx, publish_header(kmqtt_of(state.kii)->_buff_size + 1),
                [&call_recv](char*, size_t, size_t*) {
            ++call_recv;
            return EBISU_SOCK_AGAIN;
        });

        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        _mqtt_state_recv_ready(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_recv == 1 );
    }

    SECTION("wait, receiving a message: got EBISU_SOCK_FAIL discarding it") {
        int call_recv = 0;
        serve_header_then(mqtt_ctx, publish_header(kmqtt_of(state.kii)->_buff_size + 1),
                [&call_recv](char*, size_t, size_t*) {
            ++call_recv;
            return EBISU_SOCK_FAIL;
        });

        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        _mqtt_state_recv_ready(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_recv == 1 );
    }

    SECTION("wait, receiving a message: got EBISU_SOCK_AGAIN reading it") {
        int call_recv = 0;
        serve_header_then(mqtt_ctx, publish_header(kmqtt_of(state.kii)->_buff_size - 1),
                [&call_recv](char*, size_t, size_t*) {
            ++call_recv;
            return EBISU_SOCK_AGAIN;
        });

        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        _mqtt_state_recv_ready(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_recv == 1 );
    }

    SECTION("wait, receiving a message: got EBISU_SOCK_FAIL reading it") {
        int call_recv = 0;
        serve_header_then(mqtt_ctx, publish_header(kmqtt_of(state.kii)->_buff_size - 1),
                [&call_recv](char*, size_t, size_t*) {
            ++call_recv;
            return EBISU_SOCK_FAIL;
        });

        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        _mqtt_state_recv_ready(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_recv == 1 );
    }

    // The topic length is the first two bytes of the message, so it can claim
    // more than the message holds. Subtracting it from the message size then
    // wrapped around and the callback was handed a length near SIZE_MAX.
    // It is malformed, which MQTT has the client close the connection for.
    SECTION("wait, receiving a message: reconnects on a message whose topic is longer than the message") {
        const std::string packet("\x00\x10" "abc", 5); // topic length 16
        size_t served = 0;
        serve_header_then(mqtt_ctx, publish_header(packet.length()),
                [=, &served](char* buffer, size_t length_to_read, size_t* out_actual_length) {
            *out_actual_length = packet.copy(buffer, length_to_read, served);
            served += *out_actual_length;
            return EBISU_SOCK_OK;
        });
        bool call_push = false;
        size_t push_length = 0;
        push_ctx.on_push = [&call_push, &push_length](const kii_mqtt_message_t* message) {
            call_push = true;
            push_length = message->payload_length;
        };

        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        _mqtt_state_recv_ready(&state);
        CAPTURE( push_length );
        REQUIRE( call_push == false );
        REQUIRE( served == packet.length() );
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
    }

    SECTION("wait, receiving a message: reconnects on a one-byte message, too short for a topic length") {
        const std::string packet("\x00", 1);
        size_t served = 0;
        serve_header_then(mqtt_ctx, publish_header(packet.length()),
                [=, &served](char* buffer, size_t length_to_read, size_t* out_actual_length) {
            *out_actual_length = packet.copy(buffer, length_to_read, served);
            served += *out_actual_length;
            return EBISU_SOCK_OK;
        });
        bool call_push = false;
        size_t push_length = 0;
        push_ctx.on_push = [&call_push, &push_length](const kii_mqtt_message_t* message) {
            call_push = true;
            push_length = message->payload_length;
        };

        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        _mqtt_state_recv_ready(&state);
        CAPTURE( push_length );
        REQUIRE( call_push == false );
        REQUIRE( served == packet.length() );
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
    }

    // Nothing to read after the fixed header, which is no failed receive but
    // a message without the topic MQTT requires.
    SECTION("wait, receiving a message: reconnects on an empty message") {
        int call_recv = 0;
        serve_header_then(mqtt_ctx, publish_header(0), [&call_recv](char*, size_t, size_t*) {
            ++call_recv;
            return EBISU_SOCK_FAIL;
        });
        bool call_push = false;
        push_ctx.on_push = [&call_push](const kii_mqtt_message_t* message) {
            call_push = true;
        };

        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        _mqtt_state_recv_ready(&state);
        REQUIRE( call_push == false );
        REQUIRE( call_recv == 0 );
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
    }

    // The boundary: a topic that exactly fills the message is valid.
    SECTION("wait, receiving a message: passes an empty payload when the topic fills the message") {
        const std::string packet("\x00\x03" "abc", 5);
        size_t served = 0;
        serve_header_then(mqtt_ctx, publish_header(packet.length()),
                [=, &served](char* buffer, size_t length_to_read, size_t* out_actual_length) {
            *out_actual_length = packet.copy(buffer, length_to_read, served);
            served += *out_actual_length;
            return EBISU_SOCK_OK;
        });
        bool call_push = false;
        const char* mqtt_buffer = kmqtt_of(state.kii)->_buff;
        push_ctx.on_push = [=, &call_push](const kii_mqtt_message_t* message) {
            call_push = true;
            REQUIRE( message->payload - mqtt_buffer == 5 );
            REQUIRE( message->payload_length == 0 );
        };

        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        _mqtt_state_recv_ready(&state);
        REQUIRE( call_push );
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECV_READY );
    }

    // char is signed on x86, among others: reading the length bytes as char
    // turned 0xC8 into 0xFFFFFFC8, so a topic of 128 bytes or more got the
    // wrong length.
    SECTION("wait, receiving a message: reads a topic length byte of 0x80 or more as unsigned") {
        std::string packet("\x00\xC8", 2); // topic length 200
        packet.append(200, 't');
        packet.append("{}");
        size_t served = 0;
        serve_header_then(mqtt_ctx, publish_header(packet.length()),
                [=, &served](char* buffer, size_t length_to_read, size_t* out_actual_length) {
            *out_actual_length = packet.copy(buffer, length_to_read, served);
            served += *out_actual_length;
            return EBISU_SOCK_OK;
        });
        bool call_push = false;
        const char* mqtt_buffer = kmqtt_of(state.kii)->_buff;
        push_ctx.on_push = [=, &call_push](const kii_mqtt_message_t* message) {
            call_push = true;
            // As an offset: Catch would print a char* by reading through it.
            REQUIRE( message->payload - mqtt_buffer == 2 + 200 );
            REQUIRE( message->payload_length == 2 );
            REQUIRE( strncmp(message->payload, "{}", 2) == 0 );
        };

        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        _mqtt_state_recv_ready(&state);
        REQUIRE( call_push );
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECV_READY );
    }

    // Packets the task can't take used to be read and dropped: a PUBACK of
    // nothing it sent, or one of a reserved type. MQTT has the client close
    // the connection on them, as on any packet it doesn't allow.
    SECTION("wait: reconnects on a packet it doesn't take, reading only its fixed header") {
        const std::string packets[] = {
            std::string("\x40\x02\x00\x01", 4),
            std::string("\xf0\x00", 2),
        };
        for (const std::string& packet : packets) {
            INFO("first byte " << (int)(unsigned char)packet[0]);
            size_t served = 0;
            serve_stream(mqtt_ctx, packet + publish_packet("topic", "message"), served);
            int call_push = 0;
            push_ctx.on_push = [&call_push](const kii_mqtt_message_t*) { ++call_push; };

            as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
            _mqtt_state_recv_ready(&state);
            CHECK( served == 2 );
            CHECK( state.info.task_state == KII_MQTT_ST_RECONNECT );
            CHECK( state.info.error == KII_MQTT_ERR_OK );
            CHECK( call_push == 0 );
        }
    }

    // recv on a stream socket returns whatever is there, up to the size asked
    // for. Discarding a packet asked for 256 bytes at a time however little of
    // it was left, so when the next packet had already arrived it took the
    // start of that one too, and then read the middle of it as a fixed header.
    // A PUBLISH too large for the MQTT buffer is discarded: its last part is
    // shorter than 256 bytes.
    SECTION("wait, receiving a message: discards a message larger than the buffer without reading into the next") {
        const std::string large = publish_packet("topic", std::string(kmqtt_of(state.kii)->_buff_size, 'x'));
        const std::string payload(300, 'p');
        const std::string stream = large + publish_packet("topic", payload);
        size_t served = 0;
        serve_stream(mqtt_ctx, stream, served);
        int call_push = 0;
        push_ctx.on_push = [=, &call_push](const kii_mqtt_message_t* message) {
            ++call_push;
            REQUIRE( std::string(message->payload, message->payload_length) == payload );
        };

        // The size of a message dropped is told as the event's detail.
        std::vector<uint32_t> too_large;
        kii_set_cb_mqtt_event(&kii, [](kii_mqtt_event_t event, uint32_t detail, void* userdata) {
            if (event == KII_MQTT_EVENT_MESSAGE_TOO_LARGE) {
                static_cast<std::vector<uint32_t>*>(userdata)->push_back(detail);
            }
        }, &too_large);

        // Each wait reads a message whole, its fixed header and the rest: the
        // large one dropped, and the next one taken.
        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        _mqtt_state_recv_ready(&state);
        REQUIRE( too_large.size() == 1 );
        REQUIRE( too_large[0] > kmqtt_of(state.kii)->_buff_size );
        CHECK( served == large.length() );
        REQUIRE( call_push == 0 );
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECV_READY );

        _mqtt_state_recv_ready(&state);
        REQUIRE( too_large.size() == 1 );
        REQUIRE( call_push == 1 );
        REQUIRE( served == stream.length() );
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECV_READY );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
    }

    // PINGREQ is sent by the client's wait, once the keep-alive asks for it.
    SECTION("wait, sending PINGREQ: got EBISU_SOCK_AGAIN") {
        int call_send = 0;
        mqtt_ctx.on_send = [=, &call_send](void* socket_context, const char* buffer, size_t length, size_t* out_sent_length) {
            ++call_send;
            return EBISU_SOCK_AGAIN;
        };

        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        mqtt_ctx.kmqtt._elapsed_ms = (kii._keep_alive_interval + 1) * 1000;
        _mqtt_state_recv_ready(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_send == 1 );
        REQUIRE( mqtt_ctx.kmqtt._elapsed_ms == 0 );
    }

    SECTION("wait, sending PINGREQ: got EBISU_SOCK_FAIL") {
        int call_send = 0;
        mqtt_ctx.on_send = [=, &call_send](void* socket_context, const char* buffer, size_t length, size_t* out_sent_length) {
            ++call_send;
            return EBISU_SOCK_FAIL;
        };

        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        mqtt_ctx.kmqtt._elapsed_ms = (kii._keep_alive_interval + 1) * 1000;
        _mqtt_state_recv_ready(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_send == 1 );
        REQUIRE( mqtt_ctx.kmqtt._elapsed_ms == 0 );
    }

    SECTION("sending pingreq marks the pingresp outstanding") {
        mqtt_ctx.on_send = [=](void* socket_context, const char* buffer, size_t length, size_t* out_sent_length) {
            *out_sent_length = length;
            return EBISU_SOCK_OK;
        };

        REQUIRE( mqtt_ctx.kmqtt._pingresp_received == true );
        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        mqtt_ctx.kmqtt._elapsed_ms = (kii._keep_alive_interval + 1) * 1000;
        _mqtt_state_recv_ready(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECV_READY );
        REQUIRE( mqtt_ctx.kmqtt._pingresp_received == false );
    }

    SECTION("receiving pingresp clears the outstanding pingresp") {
        int call_recv = 0;
        serve_reads(mqtt_ctx, {
            { 0, bytes({ 0xD0 }) }, // fixed header - PINGRESP
            { 0, bytes({ 0x00 }) }, // remaining length (= 0)
        }, &call_recv);

        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        mqtt_ctx.kmqtt._pingresp_received = false;
        _mqtt_state_recv_ready(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECV_READY );
        REQUIRE( mqtt_ctx.kmqtt._pingresp_received == true );
    }

    // The point of the flag: a half-open connection can keep accepting sends
    // for many retransmission timeouts, so waiting for a send error to fail is
    // slow. An unanswered PINGREQ reconnects within one keep-alive interval.
    SECTION("an unanswered pingreq reconnects without sending another") {
        int call_send = 0;
        mqtt_ctx.on_send = [=, &call_send](void* socket_context, const char* buffer, size_t length, size_t* out_sent_length) {
            ++call_send;
            *out_sent_length = length;
            return EBISU_SOCK_OK; // the socket still looks healthy
        };

        // The next PINGREQ due, with the last one's PINGRESP not come, after
        // the client received once more for it, as it does on a socket that
        // can't tell whether something has come.
        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        mqtt_ctx.kmqtt._pingresp_received = false;
        mqtt_ctx.kmqtt._pingresp_sought = true;
        mqtt_ctx.kmqtt._elapsed_ms = (kii._keep_alive_interval + 1) * 1000;
        _mqtt_state_recv_ready(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_send == 0 );
        REQUIRE( mqtt_ctx.kmqtt._elapsed_ms == 0 );
    }

    // _init_mqtt_state() runs once, before the state loop, and RECONNECT goes
    // to SOCK_CONNECT inside it. If the flag were not cleared when the new
    // connection is established, the first PINGREQ after any reconnect would
    // see the previous connection's false and reconnect again, forever.
    SECTION("a reconnect does not leave the flag set for the new connection") {
        int call_recv = 0;
        serve_reads(mqtt_ctx, {
            { 0, bytes({ 0x20 }) }, // fixed header - CONNACK
            { 0, bytes({ 0x02 }) }, // remaining length (= 2)
            { 0, bytes({ 0x00, 0x00 }) }, // variable header: session present + return code 0
        }, &call_recv);

        // As left behind by the connection that died with a PINGREQ in flight.
        mqtt_ctx.kmqtt._pingresp_received = false;
        ready_to_connect(&state, mqtt_ctx);
        _mqtt_state_sock_connect(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECV_SUBACK );
        REQUIRE( mqtt_ctx.kmqtt._pingresp_received == true );

        int call_send = 0;
        mqtt_ctx.on_send = [=, &call_send](void* socket_context, const char* buffer, size_t length, size_t* out_sent_length) {
            ++call_send;
            *out_sent_length = length;
            return EBISU_SOCK_OK;
        };
        // Subscribed, as the next step leaves it, with a PINGREQ due.
        state.info.task_state = KII_MQTT_ST_RECV_READY;
        mqtt_ctx.kmqtt._elapsed_ms = (kii._keep_alive_interval + 1) * 1000;
        _mqtt_state_recv_ready(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECV_READY );
        REQUIRE( call_send == 1 );
    }

    // When the broker closed the connection partway through a packet, reading
    // the rest of it took each 0-byte read for no progress yet and called recv
    // again, forever: the task spun without a delay, never reconnecting and
    // never asking the continue callback whether to stop.
    SECTION("connect, receiving CONNACK: reconnects when the stream ends in the fixed header") {
        int call_recv = 0;
        recv_then_end_of_stream(mqtt_ctx, "\x20", call_recv);

        ready_to_connect(&state, mqtt_ctx);
        _mqtt_state_sock_connect(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        // The type, then the remaining length, which is where the end is
        // noticed.
        REQUIRE( call_recv == 2 );
    }

    SECTION("wait, receiving a message: reconnects when the stream ends partway through a message") {
        int call_recv = 0;
        // The fixed header, of a remaining length of 17, then the topic's
        // length 5, the topic, and 3 of the 10 bytes of the body.
        recv_then_end_of_stream(mqtt_ctx,
                publish_header(17) + std::string("\x00\x05" "topic" "abc", 10), call_recv);
        bool call_push = false;
        push_ctx.on_push = [&call_push](const kii_mqtt_message_t* message) {
            call_push = true;
        };

        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        mqtt_ctx.kmqtt._elapsed_ms = 1000;
        _mqtt_state_recv_ready(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( mqtt_ctx.kmqtt._elapsed_ms == 0 );
        REQUIRE( call_push == false );
        // Two for the fixed header, then the rest, which ends.
        REQUIRE( call_recv == 2 + 2 );
    }

    SECTION("wait, receiving a message: reconnects when the stream ends partway through a message it discards") {
        int call_recv = 0;
        // The fixed header, of three bytes, the topic's length and the topic,
        // then the rest 256 bytes at a time, so two reads of it, then the
        // end.
        const std::string header = publish_header(kmqtt_of(state.kii)->_buff_size + 1);
        REQUIRE( header.length() == 3 );
        recv_then_end_of_stream(mqtt_ctx,
                header + std::string("\x00\x05" "topic", 7) + std::string(293, 'x'), call_recv);

        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        mqtt_ctx.kmqtt._elapsed_ms = 1000;
        _mqtt_state_recv_ready(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( mqtt_ctx.kmqtt._elapsed_ms == 0 );
        REQUIRE( call_recv == 3 + 5 );
    }

    // The end of the stream used to read as a header of type 0 and length 0,
    // which recv ready discarded, and discarding nothing reported a failure:
    // it reconnected only by way of that. Now it reconnects on the end itself,
    // without reading on. Reporting the end as a failure instead would make
    // recv ready take it for a receive timeout and wait on until the
    // keep-alive interval ran out.
    SECTION("wait: reconnects when the stream ends between packets") {
        int call_recv = 0;
        recv_then_end_of_stream(mqtt_ctx, "", call_recv);

        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        mqtt_ctx.kmqtt._elapsed_ms = 1000;
        _mqtt_state_recv_ready(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( mqtt_ctx.kmqtt._elapsed_ms == 0 );
        REQUIRE( call_recv == 1 );
    }

    // MQTT's remaining length is at most four bytes, the last without the
    // continuation bit.
    SECTION("wait: reconnects on a remaining length that does not end") {
        int call_recv = 0;
        recv_then_end_of_stream(mqtt_ctx, "\x30\xff\xff\xff\xff\x00", call_recv);

        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        mqtt_ctx.kmqtt._elapsed_ms = 1000;
        _mqtt_state_recv_ready(&state);
        CHECK( state.info.task_state == KII_MQTT_ST_RECONNECT );
        CHECK( state.info.error == KII_MQTT_ERR_OK );
        CHECK( call_recv == 5 );
    }

    // The end of the stream right after a packet's first byte used to read as
    // a remaining length of 0, so a PINGRESP's type byte counted as the
    // PINGRESP and a PUBLISH's moved on to reading the message.
    SECTION("wait: reconnects when the stream ends after a packet's type") {
        const struct {
            const char* name;
            char type;
        } packets[] = {
            { "PINGRESP", '\xd0' },
            { "PUBLISH", '\x30' },
            { "PUBACK", '\x40' },
        };
        for (const auto& packet : packets) {
            INFO(packet.name);
            int call_recv = 0;
            recv_then_end_of_stream(mqtt_ctx, std::string(1, packet.type), call_recv);

            as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
            mqtt_ctx.kmqtt._pingresp_received = false;
            mqtt_ctx.kmqtt._elapsed_ms = 1000;
            _mqtt_state_recv_ready(&state);
            CHECK( state.info.task_state == KII_MQTT_ST_RECONNECT );
            CHECK( state.info.error == KII_MQTT_ERR_OK );
            CHECK( mqtt_ctx.kmqtt._elapsed_ms == 0 );
            CHECK( mqtt_ctx.kmqtt._pingresp_received == false );
            CHECK( call_recv == 2 );
        }
    }
}
