#include "catch_amalgamated.hpp"
#include "kii.h"
#include "kii_mqtt_task.h"
#include "http_script.h"
#include "task_needs.h"
#include "mqtt_ctx.h"

#include <stdint.h>
#include <string.h>
#include <deque>
#include <functional>
#include <memory>
#include <sstream>
#include <set>
#include <string>
#include <vector>

// A QoS 0 PUBLISH as the broker sends it: the fixed header, then the topic
// length, the topic and the payload, with no packet identifier.
static std::string publish_packet(const std::string& topic, const std::string& payload)
{
    std::string packet("\x30", 1);
    size_t remaining_length = 2 + topic.length() + payload.length();
    do {
        char byte = remaining_length % 128;
        remaining_length /= 128;
        if (remaining_length > 0) {
            byte |= 0x80;
        }
        packet += byte;
    } while (remaining_length > 0);
    packet += (char)(topic.length() >> 8);
    packet += (char)(topic.length() & 0xff);
    return packet + topic + payload;
}

// A QoS 1 PUBLISH, which carries a packet identifier after the topic. byte1 is
// the fixed header's first byte, 0x32 unless the DUP or RETAIN flag is wanted.
static std::string publish_qos1_packet(const std::string& topic, uint16_t id,
        const std::string& payload, char byte1 = 0x32)
{
    std::string id_bytes;
    id_bytes += (char)(id >> 8);
    id_bytes += (char)(id & 0xff);
    // Built as QoS 0's with the identifier at the payload's start, whose
    // remaining length counts it.
    std::string packet = publish_packet(topic, id_bytes + payload);
    packet[0] = byte1;
    return packet;
}

// Serves data as recv on a stream socket does: whatever is left of it, up to
// the size asked for. Once all of it has been read, nothing more arrives, so
// reports what a socket whose receive timeout ran out reports.
static void serve_stream(khct::cb::SockCtx& ctx, const std::string& data, size_t& served)
{
    ctx.on_recv = [data, &served](void* socket_context, char* buffer, size_t length_to_read, size_t* out_actual_length) {
        if (served == data.length()) {
            return EBISU_SOCK_FAIL;
        }
        *out_actual_length = data.copy(buffer, length_to_read, served);
        served += *out_actual_length;
        return EBISU_SOCK_OK;
    };
}

TEST_CASE( "MQTT state test" ) {
    const size_t kii_buff_size = 1024;
    char kii_buff[kii_buff_size];
    const size_t mqtt_buff_size = 1024;
    char mqtt_buff[mqtt_buff_size];

    kii_t kii;
    kii_init(&kii);
    khct::cb::MqttCtx mqtt_ctx;
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    kii_set_site(&kii, "api.kii.com");
    kii_set_app_id(&kii, "dummyAppID");
    kii_set_buff(&kii, kii_buff, kii_buff_size);
    mqtt_ctx.set_buff(mqtt_buff, mqtt_buff_size);
    kii._keep_alive_interval = 300;
    // A receive timeout below the keep-alive, which kmqtt needs to connect.
    mqtt_ctx.set_to_recv(15);

    khct::cb::HttpCtx http_ctx;
    kii_set_http(&kii, http_ctx.http());

    kii_set_system(&kii, khct::cb::delay_only_system());
    mqtt_ctx.set_system(khct::cb::delay_only_system());

    khct::cb::PushCtx push_ctx;
    kii_set_cb_mqtt_message(&kii, khct::cb::cb_push, &push_ctx);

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
    call_recv = 0;
    mqtt_ctx.on_recv = [=, &call_recv](void* socket_context, char* buffer, size_t length_to_read, size_t* out_actual_length) {
        switch (call_recv) {
            case 0: // fixed header - control packet type(2)
                REQUIRE( length_to_read == 1);
                buffer[0] = 0x20;
                *out_actual_length = 1;
                break;
            case 1: // fixed header - remaining length (= 2)
                REQUIRE( length_to_read == 1);
                buffer[0] = 0x02;
                *out_actual_length = 1;
                break;
            case 2: // variable header (2 bytes)
                REQUIRE( length_to_read == 2);
                buffer[0] = 0x00;
                buffer[1] = 0x00;
                *out_actual_length = 2;
                break;
            default:
                FAIL();
                break;
        }
        ++call_recv;
        return EBISU_SOCK_OK;
    };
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
    call_recv = 0;
    mqtt_ctx.on_recv = [=, &call_recv](void* socket_context, char* buffer, size_t length_to_read, size_t* out_actual_length) {
        switch (call_recv) {
            case 0: // fixed header - control packet type(9)
                REQUIRE( length_to_read == 1);
                buffer[0] = (char)0x90;
                *out_actual_length = 1;
                break;
            case 1: // fixed header - remaining length (= 3)
                REQUIRE( length_to_read == 1);
                buffer[0] = 0x03;
                *out_actual_length = 1;
                break;
            case 2: // variable header (3 bytes)
                REQUIRE( length_to_read == 3);
                buffer[0] = 0x00; // identifier MSB.
                buffer[1] = 0x01; // identifier LSB.
                buffer[2] = 0x00; // payload(return code: Success - Maximum QOS 0)
                *out_actual_length = 3;
                break;
            default:
                FAIL();
                break;
        }
        ++call_recv;
        return EBISU_SOCK_OK;
    };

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
    call_recv = 0;
    mqtt_ctx.on_recv = [=, &call_recv](void* socket_context, char* buffer, size_t length_to_read, size_t* out_actual_length) {
        switch (call_recv) {
            case 0: // fixed header - Publish
                REQUIRE( length_to_read == 1);
                buffer[0] = 0x30;
                *out_actual_length = 1;
                break;
            case 1: // fixed header - remaining length[0] (= 306)
                REQUIRE( length_to_read == 1);
                buffer[0] = (char)0xb2;
                *out_actual_length = 1;
                break;
            case 2: // fixed header - remaining length[1] (= 306)
                REQUIRE( length_to_read == 1);
                buffer[0] = 0x02;
                *out_actual_length = 1;
                break;
            case 3: // the rest of it, asked for whole
                REQUIRE( length_to_read == 306 );
                REQUIRE( message_rest.size() == 306 );
                *out_actual_length = message_rest.copy(buffer, length_to_read);
                break;
            default:
                FAIL();
                break;
        }
        ++call_recv;
        return EBISU_SOCK_OK;
    };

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

    call_recv = 0;
    mqtt_ctx.on_recv = [=, &call_recv](void* socket_context, char* buffer, size_t length_to_read, size_t* out_actual_length) {
        switch (call_recv) {
            case 0: // fixed header - PingResp
                REQUIRE( length_to_read == 1);
                buffer[0] = 0xD0;
                *out_actual_length = 1;
                break;
            case 1: // fixed header - remaining length (= 0)
                REQUIRE( length_to_read == 1);
                buffer[0] = (char)0x00;
                *out_actual_length = 1;
                break;
            default:
                FAIL();
                break;
        }
        ++call_recv;
        return EBISU_SOCK_OK;
    };

    _mqtt_state_recv_ready(&state);
    REQUIRE( state.info.task_state == KII_MQTT_ST_RECV_READY );
    REQUIRE( state.info.error == KII_MQTT_ERR_OK );
    REQUIRE( call_recv == 2 );

    call_recv = 0;
    mqtt_ctx.on_recv = [=, &call_recv](void* socket_context, char* buffer, size_t length_to_read, size_t* out_actual_length) {
        switch (call_recv) {
            case 0: // fixed header - a reserved type
                REQUIRE( length_to_read == 1);
                buffer[0] = 0xF0;
                *out_actual_length = 1;
                break;
            case 1: // fixed header - remaining length (= 4)
                REQUIRE( length_to_read == 1);
                buffer[0] = (char)0x04;
                *out_actual_length = 1;
                break;
            default:
                // Refused without reading the rest.
                FAIL();
                break;
        }
        ++call_recv;
        return EBISU_SOCK_OK;
    };

    // The client closes the connection it refuses the packet on.
    REQUIRE( call_mqtt_close == 0 );
    _mqtt_state_recv_ready(&state);
    REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
    REQUIRE( state.info.error == KII_MQTT_ERR_OK );
    REQUIRE( call_recv == 2 );
    REQUIRE( call_mqtt_close == 1 );
}

// Serves data, then reports the end of the stream as ebisu_socket.h
// has a callback report that the peer closed the connection: EBISU_SOCK_OK with
// 0 bytes. A reader that does not stop there gets EBISU_SOCK_FAIL from the
// 100th call on, so that it fails the test's count of calls instead of
// hanging the test.
static void recv_then_end_of_stream(khct::cb::SockCtx& ctx, const std::string& data, int& call_recv)
{
    size_t served = 0;
    ctx.on_recv = [data, served, &call_recv](void* socket_context, char* buffer, size_t length_to_read, size_t* out_actual_length) mutable {
        ++call_recv;
        if (call_recv >= 100) {
            return EBISU_SOCK_FAIL;
        }
        *out_actual_length = data.copy(buffer, length_to_read, served);
        served += *out_actual_length;
        return EBISU_SOCK_OK;
    };
}

// The fixed header of a QoS 0 PUBLISH whose remaining length is length.
static std::string publish_header(size_t length)
{
    std::string header("\x30", 1);
    do {
        char byte = length % 128;
        length /= 128;
        if (length > 0) {
            byte |= 0x80;
        }
        header += byte;
    } while (length > 0);
    return header;
}

// Serves header as recv on a stream socket does, then hands each receive
// after it to rest: what reading the rest of the packet gets.
static void serve_header_then(khct::cb::SockCtx& ctx, const std::string& header,
        std::function<ebisu_sock_code_t(char* buffer, size_t length_to_read, size_t* out_actual_length)> rest)
{
    std::shared_ptr<size_t> served = std::make_shared<size_t>(0);
    ctx.on_recv = [header, rest, served](void*, char* buffer, size_t length_to_read, size_t* out_actual_length) {
        if (*served < header.size()) {
            *out_actual_length = header.copy(buffer, length_to_read, *served);
            *served += *out_actual_length;
            return EBISU_SOCK_OK;
        }
        return rest(buffer, length_to_read, out_actual_length);
    };
}

// The endpoint the task connects with, where a test has set none of its own.
static void set_endpoint(mqtt_state_t* state)
{
    kii_mqtt_endpoint_t* e = &state->endpoint;
    if (e->host[0] == '\0') {
        strcpy(e->host, "jp-mqtt-dummy.kii.com");
    }
    if (e->port_ssl == 0) {
        e->port_ssl = 8883;
    }
    if (e->port_tcp == 0) {
        e->port_tcp = 1883;
    }
    if (e->topic[0] == '\0') {
        strcpy(e->topic, "dummyTopic");
    }
    if (e->username[0] == '\0') {
        strcpy(e->username, "dummyUser");
    }
    if (e->password[0] == '\0') {
        strcpy(e->password, "dummyPassword");
    }
}

// What a test needs of the MQTT socket and hasn't set: a connect that
// succeeds, sends that take everything, and a close, which the MQTT client
// calls itself on a connection it loses or refuses.
static void socket_defaults(khct::cb::SockCtx& ctx)
{
    if (!ctx.on_connect) {
        ctx.on_connect = [](void*, const char*, uint16_t) { return EBISU_SOCK_OK; };
    }
    if (!ctx.on_send) {
        ctx.on_send = [](void*, const char*, size_t length, size_t* out_sent_length) {
            *out_sent_length = length;
            return EBISU_SOCK_OK;
        };
    }
    if (!ctx.on_close) {
        ctx.on_close = [](void*) { return EBISU_SOCK_OK; };
    }
}

// Readies the task to connect, as GET_ENDPOINT leaves it: connecting, CONNECT
// and CONNACK are one step, the MQTT client's connect, in SOCK_CONNECT.
static void ready_to_connect(mqtt_state_t* state, khct::cb::SockCtx& ctx)
{
    set_endpoint(state);
    socket_defaults(ctx);
    state->info.task_state = KII_MQTT_ST_SOCK_CONNECT;
}

// The kmqtt given to kii_set_mqtt(), as every test here gives.
static kmqtt_t* kmqtt_of(kii_t* kii)
{
    return EBISU_CONTAINER_OF(kii->_mqtt, kmqtt_t, base);
}

// As the MQTT client's connect leaves it once the broker accepted CONNECT,
// for a test that starts there without the exchange, in task_state:
// RECV_SUBACK to subscribe, RECV_READY to wait.
static void as_connected(mqtt_state_t* state, khct::cb::SockCtx& ctx,
        kii_mqtt_task_state_t task_state)
{
    set_endpoint(state);
    socket_defaults(ctx);
    kii_t* kii = state->kii;
    kmqtt_of(kii)->_sock_connected = true;
    kmqtt_of(kii)->_mqtt_connected = true;
    kmqtt_of(kii)->_keep_alive_sec = (uint16_t)kii->_keep_alive_interval;
    kmqtt_of(kii)->_clean_session = kii->_mqtt_clean_session;
    kmqtt_of(kii)->_version = kii->_mqtt_version == KII_MQTT_VERSION_3_1 ?
        EBISU_MQTT_VERSION_3_1 : EBISU_MQTT_VERSION_3_1_1;
    // The keep-alive counts from CONNECT, with no PINGREQ in flight.
    kmqtt_of(kii)->_elapsed_ms = 0;
    const ebisu_system_t* sys = kii->_system;
    if (sys != NULL && sys->ops != NULL && sys->ops->monotonic_ms != NULL) {
        kmqtt_of(kii)->_elapsed_since_ms = sys->ops->monotonic_ms(kii->_system);
    }
    kmqtt_of(kii)->_pingresp_received = true;
    kmqtt_of(kii)->_pingresp_sought = false;
    state->connected = true;
    state->info.task_state = task_state;
}

// Serves data as serve_stream() does, keeping count of what it served itself.
static void serve_bytes(khct::cb::SockCtx& ctx, const std::string& data)
{
    std::shared_ptr<size_t> served = std::make_shared<size_t>(0);
    ctx.on_recv = [data, served](void*, char* buffer, size_t length_to_read, size_t* out_actual_length) {
        if (*served == data.length()) {
            return EBISU_SOCK_FAIL;
        }
        *out_actual_length = data.copy(buffer, length_to_read, *served);
        *served += *out_actual_length;
        return EBISU_SOCK_OK;
    };
}

// CONNACK accepting the connection, without a session kept.
static const std::string connack_accepted("\x20\x02\x00\x00", 4);
// SUBACK granting QoS 0 to SUBSCRIBE's packet identifier, 1.
static const std::string suback_qos0("\x90\x03\x00\x01\x00", 5);

// Connects as the task does, from the socket's connect to CONNACK, which is
// one step, with the broker accepting CONNECT.
static void connect_accepted(mqtt_state_t* state, khct::cb::SockCtx& ctx)
{
    ready_to_connect(state, ctx);
    serve_bytes(ctx, connack_accepted);
    _mqtt_state_sock_connect(state);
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
    khct::cb::MqttCtx mqtt_ctx;
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    kii_set_site(&kii, "api.kii.com");
    kii_set_app_id(&kii, "dummyAppID");
    kii_set_buff(&kii, kii_buff, kii_buff_size);
    mqtt_ctx.set_buff(mqtt_buff, mqtt_buff_size);
    kii._keep_alive_interval = 300;
    // A receive timeout below the keep-alive, which kmqtt needs to connect.
    mqtt_ctx.set_to_recv(15);

    khct::cb::HttpCtx http_ctx;
    kii_set_http(&kii, http_ctx.http());

    kii_set_system(&kii, khct::cb::delay_only_system());
    mqtt_ctx.set_system(khct::cb::delay_only_system());

    khct::cb::PushCtx push_ctx;
    kii_set_cb_mqtt_message(&kii, khct::cb::cb_push, &push_ctx);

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
        mqtt_ctx.on_recv = [=, &call_recv](void* socket_context, char* buffer, size_t length_to_read, size_t* out_actual_length) {
            switch (call_recv) {
                case 0: // fixed header - control packet type(2)
                    return EBISU_SOCK_AGAIN;
                default:
                    FAIL();
                    break;
            }
            ++call_recv;
            return EBISU_SOCK_OK;
        };

        ready_to_connect(&state, mqtt_ctx);
        _mqtt_state_sock_connect(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_recv == 0 );
    }

    SECTION("connect, receiving CONNACK: got EBISU_SOCK_FAIL 1") {
        int call_recv = 0;
        mqtt_ctx.on_recv = [=, &call_recv](void* socket_context, char* buffer, size_t length_to_read, size_t* out_actual_length) {
            switch (call_recv) {
                case 0: // fixed header - control packet type(2)
                    return EBISU_SOCK_FAIL;
                default:
                    FAIL();
                    break;
            }
            ++call_recv;
            return EBISU_SOCK_OK;
        };

        ready_to_connect(&state, mqtt_ctx);
        _mqtt_state_sock_connect(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_recv == 0 );
    }

    SECTION("connect, receiving CONNACK: got EBISU_SOCK_AGAIN 2") {
        int call_recv = 0;
        mqtt_ctx.on_recv = [=, &call_recv](void* socket_context, char* buffer, size_t length_to_read, size_t* out_actual_length) {
            switch (call_recv) {
                case 0: // fixed header - control packet type(2)
                    REQUIRE( length_to_read == 1);
                    buffer[0] = 0x20;
                    *out_actual_length = 1;
                    break;
                case 1: // fixed header - remaining length (= 2)
                    return EBISU_SOCK_AGAIN;
                default:
                    FAIL();
                    break;
            }
            ++call_recv;
            return EBISU_SOCK_OK;
        };

        ready_to_connect(&state, mqtt_ctx);
        _mqtt_state_sock_connect(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_recv == 1 );
    }

    SECTION("connect, receiving CONNACK: got EBISU_SOCK_FAIL 2") {
        int call_recv = 0;
        mqtt_ctx.on_recv = [=, &call_recv](void* socket_context, char* buffer, size_t length_to_read, size_t* out_actual_length) {
            switch (call_recv) {
                case 0: // fixed header - control packet type(2)
                    REQUIRE( length_to_read == 1);
                    buffer[0] = 0x20;
                    *out_actual_length = 1;
                    break;
                case 1: // fixed header - remaining length (= 2)
                    return EBISU_SOCK_FAIL;
                default:
                    FAIL();
                    break;
            }
            ++call_recv;
            return EBISU_SOCK_OK;
        };

        ready_to_connect(&state, mqtt_ctx);
        _mqtt_state_sock_connect(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_recv == 1 );
    }

    SECTION("connect, receiving CONNACK: got EBISU_SOCK_AGAIN 3") {
        int call_recv = 0;
        mqtt_ctx.on_recv = [=, &call_recv](void* socket_context, char* buffer, size_t length_to_read, size_t* out_actual_length) {
            switch (call_recv) {
                case 0: // fixed header - control packet type(2)
                    REQUIRE( length_to_read == 1);
                    buffer[0] = 0x20;
                    *out_actual_length = 1;
                    break;
                case 1: // fixed header - remaining length (= 2)
                    REQUIRE( length_to_read == 1);
                    buffer[0] = 0x02;
                    *out_actual_length = 1;
                    break;
                case 2: // variable header (2 bytes)
                    return EBISU_SOCK_AGAIN;
                default:
                    FAIL();
                    break;
            }
            ++call_recv;
            return EBISU_SOCK_OK;
        };

        ready_to_connect(&state, mqtt_ctx);
        _mqtt_state_sock_connect(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_recv == 2 );
    }

    SECTION("connect, receiving CONNACK: got EBISU_SOCK_FAIL 3") {
        int call_recv = 0;
        mqtt_ctx.on_recv = [=, &call_recv](void* socket_context, char* buffer, size_t length_to_read, size_t* out_actual_length) {
            switch (call_recv) {
                case 0: // fixed header - control packet type(2)
                    REQUIRE( length_to_read == 1);
                    buffer[0] = 0x20;
                    *out_actual_length = 1;
                    break;
                case 1: // fixed header - remaining length (= 2)
                    REQUIRE( length_to_read == 1);
                    buffer[0] = 0x02;
                    *out_actual_length = 1;
                    break;
                case 2: // variable header (2 bytes)
                    return EBISU_SOCK_FAIL;
                default:
                    FAIL();
                    break;
            }
            ++call_recv;
            return EBISU_SOCK_OK;
        };

        ready_to_connect(&state, mqtt_ctx);
        _mqtt_state_sock_connect(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_recv == 2 );
    }

    SECTION("connect, receiving CONNACK: no CONNACK type") {
        int call_recv = 0;
        mqtt_ctx.on_recv = [=, &call_recv](void* socket_context, char* buffer, size_t length_to_read, size_t* out_actual_length) {
            switch (call_recv) {
                case 0: // fixed header - control packet type(2)
                    REQUIRE( length_to_read == 1);
                    buffer[0] = 0x90; // type SUBACK.
                    *out_actual_length = 1;
                    break;
                case 1: // fixed header - remaining length (= 2)
                    REQUIRE( length_to_read == 1);
                    buffer[0] = 0x02;
                    *out_actual_length = 1;
                    break;
                default:
                    FAIL();
                    break;
            }
            ++call_recv;
            return EBISU_SOCK_OK;
        };

        ready_to_connect(&state, mqtt_ctx);
        _mqtt_state_sock_connect(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_recv == 2 );
    }

    SECTION("connect, receiving CONNACK: receive Failure.") {
        int call_recv = 0;
        mqtt_ctx.on_recv = [=, &call_recv](void* socket_context, char* buffer, size_t length_to_read, size_t* out_actual_length) {
            switch (call_recv) {
                case 0: // fixed header - control packet type(2)
                    REQUIRE( length_to_read == 1);
                    buffer[0] = 0x20;
                    *out_actual_length = 1;
                    break;
                case 1: // fixed header - remaining length (= 2)
                    REQUIRE( length_to_read == 1);
                    buffer[0] = 0x02;
                    *out_actual_length = 1;
                    break;
                case 2: // variable header (2 bytes)
                    REQUIRE( length_to_read == 2);
                    buffer[0] = 0x00;
                    buffer[1] = 0x01; // return code(Connection Refused).
                    *out_actual_length = 2;
                    break;
                default:
                    FAIL();
                    break;
            }
            ++call_recv;
            return EBISU_SOCK_OK;
        };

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
        mqtt_ctx.on_recv = [=, &call_recv](void* socket_context, char* buffer, size_t length_to_read, size_t* out_actual_length) {
            switch (call_recv) {
                case 0: // fixed header - control packet type(2)
                    REQUIRE( length_to_read == 1);
                    buffer[0] = 0x20;
                    *out_actual_length = 1;
                    break;
                case 1: // fixed header - remaining length (= 2)
                    REQUIRE( length_to_read == 1);
                    buffer[0] = 0x02;
                    *out_actual_length = 1;
                    break;
                case 2: // variable header (2 bytes)
                    REQUIRE( length_to_read == 2);
                    buffer[0] = 0x00;
                    buffer[1] = 0x04; // return code(Bad user name or password).
                    *out_actual_length = 2;
                    break;
                default:
                    FAIL();
                    break;
            }
            ++call_recv;
            return EBISU_SOCK_OK;
        };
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
        mqtt_ctx.on_recv = [=, &call_recv](void* socket_context, char* buffer, size_t length_to_read, size_t* out_actual_length) {
            switch (call_recv) {
                case 0: // fixed header - control packet type(2)
                    REQUIRE( length_to_read == 1);
                    buffer[0] = 0x20;
                    *out_actual_length = 1;
                    break;
                case 1: // fixed header - remaining length (= 2)
                    REQUIRE( length_to_read == 1);
                    buffer[0] = 0x02;
                    *out_actual_length = 1;
                    break;
                case 2: // variable header (2 bytes)
                    REQUIRE( length_to_read == 2);
                    buffer[0] = 0x00;
                    buffer[1] = 0x05; // return code(Not authorized).
                    *out_actual_length = 2;
                    break;
                default:
                    FAIL();
                    break;
            }
            ++call_recv;
            return EBISU_SOCK_OK;
        };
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
        mqtt_ctx.on_recv = [=, &call_recv](void* socket_context, char* buffer, size_t length_to_read, size_t* out_actual_length) {
            switch (call_recv) {
                case 0: // fixed header - control packet type(2)
                    REQUIRE( length_to_read == 1);
                    buffer[0] = 0x20;
                    *out_actual_length = 1;
                    break;
                case 1: // fixed header - remaining length (= 2)
                    REQUIRE( length_to_read == 1);
                    buffer[0] = 0x02;
                    *out_actual_length = 1;
                    break;
                case 2: // variable header (2 bytes)
                    REQUIRE( length_to_read == 2);
                    buffer[0] = 0x00;
                    buffer[1] = 0x03; // return code(Server unavailable).
                    *out_actual_length = 2;
                    break;
                default:
                    FAIL();
                    break;
            }
            ++call_recv;
            return EBISU_SOCK_OK;
        };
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
        mqtt_ctx.on_recv = [=, &call_recv](void* socket_context, char* buffer, size_t length_to_read, size_t* out_actual_length) {
            switch (call_recv) {
                case 0: // fixed header - control packet type(9)
                    return EBISU_SOCK_AGAIN;
                    break;
                default:
                    FAIL();
                    break;
            }
            ++call_recv;
            return EBISU_SOCK_OK;
        };

        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_SUBACK);
        _mqtt_state_recv_suback(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_recv == 0 );
    }

    SECTION("subscribe, receiving SUBACK: got EBISU_SOCK_FAIL 1") {
        int call_recv = 0;
        mqtt_ctx.on_recv = [=, &call_recv](void* socket_context, char* buffer, size_t length_to_read, size_t* out_actual_length) {
            switch (call_recv) {
                case 0: // fixed header - control packet type(9)
                    return EBISU_SOCK_FAIL;
                    break;
                default:
                    FAIL();
                    break;
            }
            ++call_recv;
            return EBISU_SOCK_OK;
        };

        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_SUBACK);
        _mqtt_state_recv_suback(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_recv == 0 );
    }

    SECTION("subscribe, receiving SUBACK: got EBISU_SOCK_AGAIN 2") {
        int call_recv = 0;
        mqtt_ctx.on_recv = [=, &call_recv](void* socket_context, char* buffer, size_t length_to_read, size_t* out_actual_length) {
            switch (call_recv) {
                case 0: // fixed header - control packet type(9)
                    REQUIRE( length_to_read == 1);
                    buffer[0] = (char)0x90;
                    *out_actual_length = 1;
                    break;
                case 1: // fixed header - remaining length (= 3)
                    return EBISU_SOCK_AGAIN;
                    break;
                default:
                    FAIL();
                    break;
            }
            ++call_recv;
            return EBISU_SOCK_OK;
        };

        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_SUBACK);
        _mqtt_state_recv_suback(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_recv == 1 );
    }

    SECTION("subscribe, receiving SUBACK: got EBISU_SOCK_FAIL 2") {
        int call_recv = 0;
        mqtt_ctx.on_recv = [=, &call_recv](void* socket_context, char* buffer, size_t length_to_read, size_t* out_actual_length) {
            switch (call_recv) {
                case 0: // fixed header - control packet type(9)
                    REQUIRE( length_to_read == 1);
                    buffer[0] = (char)0x90;
                    *out_actual_length = 1;
                    break;
                case 1: // fixed header - remaining length (= 3)
                    return EBISU_SOCK_FAIL;
                    break;
                default:
                    FAIL();
                    break;
            }
            ++call_recv;
            return EBISU_SOCK_OK;
        };

        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_SUBACK);
        _mqtt_state_recv_suback(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_recv == 1 );
    }

    SECTION("subscribe, receiving SUBACK: got EBISU_SOCK_AGAIN 3") {
        int call_recv = 0;
        mqtt_ctx.on_recv = [=, &call_recv](void* socket_context, char* buffer, size_t length_to_read, size_t* out_actual_length) {
            switch (call_recv) {
                case 0: // fixed header - control packet type(9)
                    REQUIRE( length_to_read == 1);
                    buffer[0] = (char)0x90;
                    *out_actual_length = 1;
                    break;
                case 1: // fixed header - remaining length (= 3)
                    REQUIRE( length_to_read == 1);
                    buffer[0] = 0x03;
                    *out_actual_length = 1;
                    break;
                case 2: // variable header (3 bytes)
                    return EBISU_SOCK_AGAIN;
                    break;
                default:
                    FAIL();
                    break;
            }
            ++call_recv;
            return EBISU_SOCK_OK;
        };

        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_SUBACK);
        _mqtt_state_recv_suback(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_recv == 2 );
    }

    SECTION("subscribe, receiving SUBACK: got EBISU_SOCK_FAIL 3") {
        int call_recv = 0;
        mqtt_ctx.on_recv = [=, &call_recv](void* socket_context, char* buffer, size_t length_to_read, size_t* out_actual_length) {
            switch (call_recv) {
                case 0: // fixed header - control packet type(9)
                    REQUIRE( length_to_read == 1);
                    buffer[0] = (char)0x90;
                    *out_actual_length = 1;
                    break;
                case 1: // fixed header - remaining length (= 3)
                    REQUIRE( length_to_read == 1);
                    buffer[0] = 0x03;
                    *out_actual_length = 1;
                    break;
                case 2: // variable header (3 bytes)
                    return EBISU_SOCK_FAIL;
                    break;
                default:
                    FAIL();
                    break;
            }
            ++call_recv;
            return EBISU_SOCK_OK;
        };

        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_SUBACK);
        _mqtt_state_recv_suback(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_recv == 2 );
    }

    SECTION("subscribe, receiving SUBACK: no SUBACK type") {
        int call_recv = 0;
        mqtt_ctx.on_recv = [=, &call_recv](void* socket_context, char* buffer, size_t length_to_read, size_t* out_actual_length) {
            switch (call_recv) {
                case 0: // fixed header - control packet type(9)
                    REQUIRE( length_to_read == 1);
                    buffer[0] = (char)0x20;// CONNACK.
                    *out_actual_length = 1;
                    break;
                case 1: // fixed header - remaining length (= 3)
                    REQUIRE( length_to_read == 1);
                    buffer[0] = 0x03;
                    *out_actual_length = 1;
                    break;
                default:
                    FAIL();
                    break;
            }
            ++call_recv;
            return EBISU_SOCK_OK;
        };

        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_SUBACK);
        _mqtt_state_recv_suback(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_recv == 2 );
    }

    SECTION("subscribe, receiving SUBACK: receive Failure") {
        int call_recv = 0;
        mqtt_ctx.on_recv = [=, &call_recv](void* socket_context, char* buffer, size_t length_to_read, size_t* out_actual_length) {
            switch (call_recv) {
                case 0: // fixed header - control packet type(9)
                    REQUIRE( length_to_read == 1);
                    buffer[0] = (char)0x90;
                    *out_actual_length = 1;
                    break;
                case 1: // fixed header - remaining length (= 3)
                    REQUIRE( length_to_read == 1);
                    buffer[0] = 0x03;
                    *out_actual_length = 1;
                    break;
                case 2: // variable header (3 bytes)
                    REQUIRE( length_to_read == 3);
                    buffer[0] = 0x00; // identifier MSB.
                    buffer[1] = 0x01; // identifier LSB.
                    buffer[2] = 0x80; // payload(return code: Failure)
                    *out_actual_length = 3;
                    break;
                default:
                    FAIL();
                    break;
            }
            ++call_recv;
            return EBISU_SOCK_OK;
        };

        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_SUBACK);
        _mqtt_state_recv_suback(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_recv == 3 );
    }

    SECTION("wait: got EBISU_SOCK_AGAIN 1") {
        int call_recv = 0;
        mqtt_ctx.on_recv = [=, &call_recv](void* socket_context, char* buffer, size_t length_to_read, size_t* out_actual_length) {
            switch (call_recv) {
                case 0: // fixed header - Publish
                    return EBISU_SOCK_AGAIN;
                default:
                    FAIL();
                    break;
            }
            ++call_recv;
            return EBISU_SOCK_OK;
        };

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
        mqtt_ctx.on_recv = [=, &call_recv](void* socket_context, char* buffer, size_t length_to_read, size_t* out_actual_length) {
            switch (call_recv) {
                case 0: // fixed header - Publish
                    return EBISU_SOCK_FAIL;
                default:
                    FAIL();
                    break;
            }
            ++call_recv;
            return EBISU_SOCK_OK;
        };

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
        mqtt_ctx.on_recv = [=, &call_recv](void* socket_context, char* buffer, size_t length_to_read, size_t* out_actual_length) {
            switch (call_recv) {
                case 0: // fixed header - Publish
                    REQUIRE( length_to_read == 1);
                    buffer[0] = 0x30;
                    *out_actual_length = 1;
                    break;
                case 1: // fixed header - remaining length[0]
                    return EBISU_SOCK_AGAIN;
                default:
                    FAIL();
                    break;
            }
            ++call_recv;
            return EBISU_SOCK_OK;
        };

        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        _mqtt_state_recv_ready(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECONNECT );
        REQUIRE( state.info.error == KII_MQTT_ERR_OK );
        REQUIRE( call_recv == 1 );
    }

    SECTION("wait: got EBISU_SOCK_FAIL 2") {
        int call_recv = 0;
        mqtt_ctx.on_recv = [=, &call_recv](void* socket_context, char* buffer, size_t length_to_read, size_t* out_actual_length) {
            switch (call_recv) {
                case 0: // fixed header - Publish
                    REQUIRE( length_to_read == 1);
                    buffer[0] = 0x30;
                    *out_actual_length = 1;
                    break;
                case 1: // fixed header - remaining length[0]
                    return EBISU_SOCK_FAIL;
                default:
                    FAIL();
                    break;
            }
            ++call_recv;
            return EBISU_SOCK_OK;
        };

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
        mqtt_ctx.on_recv = [=, &call_recv](void* socket_context, char* buffer, size_t length_to_read, size_t* out_actual_length) {
            switch (call_recv) {
                case 0: // fixed header - PINGRESP
                    buffer[0] = (char)0xD0;
                    *out_actual_length = 1;
                    break;
                default: // remaining length (= 0)
                    buffer[0] = 0x00;
                    *out_actual_length = 1;
                    break;
            }
            ++call_recv;
            return EBISU_SOCK_OK;
        };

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
        mqtt_ctx.on_recv = [=, &call_recv](void* socket_context, char* buffer, size_t length_to_read, size_t* out_actual_length) {
            switch (call_recv) {
                case 0: // fixed header - CONNACK
                    buffer[0] = (char)0x20;
                    *out_actual_length = 1;
                    break;
                case 1: // remaining length (= 2)
                    buffer[0] = 0x02;
                    *out_actual_length = 1;
                    break;
                default: // variable header: session present + return code 0
                    buffer[0] = 0x00;
                    buffer[1] = 0x00;
                    *out_actual_length = 2;
                    break;
            }
            ++call_recv;
            return EBISU_SOCK_OK;
        };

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

// CONNECT names MQTT 3.1.1, where it used to name 3.1, which a broker with
// nothing later can still be given.
TEST_CASE( "The version of MQTT CONNECT names" ) {
    char mqtt_buff[1024];
    kii_t kii;
    kii_init(&kii);
    khct::cb::MqttCtx mqtt_ctx;
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    mqtt_ctx.set_buff(mqtt_buff, sizeof(mqtt_buff));
    kii._keep_alive_interval = 300;
    // A receive timeout below the keep-alive, which kmqtt needs to connect.
    mqtt_ctx.set_to_recv(15);
    std::string sent;
    mqtt_ctx.on_send = [&sent](void*, const char* buffer, size_t length, size_t* out_sent_length) {
        sent.append(buffer, length);
        *out_sent_length = length;
        return EBISU_SOCK_OK;
    };

    mqtt_state_t state;
    _init_mqtt_state(&kii, &state);
    strcpy(state.endpoint.topic, "dummyTopic");
    strcpy(state.endpoint.username, "dummyUser");
    strcpy(state.endpoint.password, "dummyPassword");
    const std::string payload(
        "\x00\x0a" "dummyTopic" "\x00\x09" "dummyUser" "\x00\x0d" "dummyPassword", 38);
    // The flags, username, password and clean session, and the keep-alive.
    const std::string flags_keep_alive("\xc2\x01\x2c", 3);

    SECTION("3.1.1 by default") {
        CHECK( kii._mqtt_version == KII_MQTT_VERSION_3_1_1 );
        connect_accepted(&state, mqtt_ctx);
        CHECK( state.info.task_state == KII_MQTT_ST_RECV_SUBACK );
        CHECK( sent == std::string("\x10\x30" "\x00\x04" "MQTT" "\x04", 9) +
                flags_keep_alive + payload );
    }

    SECTION("3.1 set") {
        kii_set_mqtt_version(&kii, KII_MQTT_VERSION_3_1);
        connect_accepted(&state, mqtt_ctx);
        CHECK( state.info.task_state == KII_MQTT_ST_RECV_SUBACK );
        CHECK( sent == std::string("\x10\x32" "\x00\x06" "MQIsdp" "\x03", 11) +
                flags_keep_alive + payload );
    }

    SECTION("3.1.1 set again") {
        kii_set_mqtt_version(&kii, KII_MQTT_VERSION_3_1);
        kii_set_mqtt_version(&kii, KII_MQTT_VERSION_3_1_1);
        connect_accepted(&state, mqtt_ctx);
        CHECK( sent.compare(0, 9, std::string("\x10\x30" "\x00\x04" "MQTT" "\x04", 9)) == 0 );
    }

    // The buffer holds 8 bytes for the fixed header, CONNECT after them, and
    // the terminator the last string is copied with: 57 bytes in 3.1.1, whose
    // protocol name is 2 shorter, and 59 in 3.1.
    SECTION("the buffer CONNECT needs") {
        const kii_mqtt_version_t version = GENERATE(KII_MQTT_VERSION_3_1_1, KII_MQTT_VERSION_3_1);
        const size_t needed = version == KII_MQTT_VERSION_3_1 ? 59 : 57;
        const bool fits = GENERATE(true, false);
        INFO("version " << version << ", buffer " << (fits ? needed : needed - 1));
        kii_set_mqtt_version(&kii, version);
        mqtt_ctx.set_buff(mqtt_buff, fits ? needed : needed - 1);
        connect_accepted(&state, mqtt_ctx);
        if (fits) {
            CHECK( state.info.task_state == KII_MQTT_ST_RECV_SUBACK );
            CHECK( sent.size() == needed - 8 - 1 + 2 );
        } else {
            CHECK( state.info.task_state == KII_MQTT_ST_ERR_EXIT );
            CHECK( state.info.error == KII_MQTT_ERR_INSUFFICIENT_BUFF );
            CHECK( sent.empty() );
        }
    }
}

// SUBSCRIBE was written into the buffer unchecked, as CONNECT's check counted
// the topic, which was its client identifier. A client identifier of the
// application's took its place there, so a buffer CONNECT fitted in could be
// too small for SUBSCRIBE's topic.
TEST_CASE( "The buffer SUBSCRIBE needs" ) {
    kii_t kii;
    kii_init(&kii);
    khct::cb::MqttCtx mqtt_ctx;
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    kii._keep_alive_interval = 300;
    // A receive timeout below the keep-alive, which kmqtt needs to connect.
    mqtt_ctx.set_to_recv(15);
    std::string sent;
    mqtt_ctx.on_send = [&sent](void*, const char* buffer, size_t length, size_t* out_sent_length) {
        sent.append(buffer, length);
        *out_sent_length = length;
        return EBISU_SOCK_OK;
    };
    REQUIRE( kii_set_mqtt_client_id(&kii, "c") == KII_ERR_OK );

    mqtt_state_t state;
    _init_mqtt_state(&kii, &state);
    const std::string topic(KII_TOPIC_MAX_SIZE - 1, 't');
    strcpy(state.endpoint.topic, topic.c_str());
    strcpy(state.endpoint.username, "u");
    strcpy(state.endpoint.password, "p");

    // 8 bytes for the fixed header, the packet identifier, 2 bytes before the
    // topic and the QoS after it.
    const size_t needed = 8 + 2 + 2 + topic.size() + 1;
    // CONNECT's, as in the test case above, is far less with this topic.
    const size_t connect_needs = 8 + 2 + 4 + 1 + 1 + 2 + (2 + 1) + (2 + 1) + (2 + 1) + 1;
    REQUIRE( connect_needs < needed );

    SECTION("CONNECT fits in what it needs") {
        // On the heap, so that a write past it is one under ASan.
        std::vector<char> buff(connect_needs);
        mqtt_ctx.set_buff(buff.data(), buff.size());
        connect_accepted(&state, mqtt_ctx);
        CHECK( state.info.task_state == KII_MQTT_ST_RECV_SUBACK );
        CHECK( sent.size() == connect_needs - 8 - 1 + 2 );
    }

    SECTION("SUBSCRIBE fails, sending nothing, in a buffer too small for its topic") {
        for (size_t size : { connect_needs, needed - 1 }) {
            INFO("buffer " << size);
            std::vector<char> buff(size);
            mqtt_ctx.set_buff(buff.data(), buff.size());
            as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_SUBACK);
            state.info.error = KII_MQTT_ERR_OK;
            _mqtt_state_recv_suback(&state);
            CHECK( state.info.task_state == KII_MQTT_ST_ERR_EXIT );
            CHECK( state.info.error == KII_MQTT_ERR_INSUFFICIENT_BUFF );
            CHECK( sent.empty() );
        }
    }

    SECTION("SUBSCRIBE fits in what it needs") {
        std::vector<char> buff(needed);
        mqtt_ctx.set_buff(buff.data(), buff.size());
        // SUBACK is read in the same step.
        serve_bytes(mqtt_ctx, suback_qos0);
        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_SUBACK);
        _mqtt_state_recv_suback(&state);
        CHECK( state.info.task_state == KII_MQTT_ST_RECV_READY );
        // The fixed header, of 2 bytes, then the rest.
        CHECK( sent == std::string("\x82\x44" "\x00\x01" "\x00\x3f", 6) + topic + std::string(1, '\0') );
    }
}

// CONNECT carries the password, which stayed in the buffer until a packet long
// enough came in over it.
TEST_CASE( "CONNECT's password is cleared from the buffer once sent" ) {
    // Defined, as the test looks through all of it.
    char mqtt_buff[256] = { 0 };
    kii_t kii;
    kii_init(&kii);
    khct::cb::MqttCtx mqtt_ctx;
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    mqtt_ctx.set_buff(mqtt_buff, sizeof(mqtt_buff));
    kii._keep_alive_interval = 300;
    // A receive timeout below the keep-alive, which kmqtt needs to connect.
    mqtt_ctx.set_to_recv(15);
    kii_set_system(&kii, khct::cb::delay_only_system());
    mqtt_ctx.set_system(khct::cb::delay_only_system());
    std::string sent;
    bool fail = false;
    mqtt_ctx.on_send = [&sent, &fail](void*, const char* buffer, size_t length, size_t* out_sent_length) {
        if (fail) {
            return EBISU_SOCK_FAIL;
        }
        sent.append(buffer, length);
        *out_sent_length = length;
        return EBISU_SOCK_OK;
    };

    mqtt_state_t state;
    _init_mqtt_state(&kii, &state);
    strcpy(state.endpoint.topic, "dummyTopic");
    strcpy(state.endpoint.username, "dummyUser");
    strcpy(state.endpoint.password, "MQTT-PASSWORD-SECRET");
    const std::string password("MQTT-PASSWORD-SECRET");

    SECTION("sent") {
        connect_accepted(&state, mqtt_ctx);
        CHECK( state.info.task_state == KII_MQTT_ST_RECV_SUBACK );
        CHECK( sent.find(password) != std::string::npos );
        CHECK( std::string(mqtt_buff, sizeof(mqtt_buff)).find(password) == std::string::npos );
    }

    SECTION("not sent") {
        fail = true;
        connect_accepted(&state, mqtt_ctx);
        CHECK( state.info.task_state == KII_MQTT_ST_RECONNECT );
        CHECK( std::string(mqtt_buff, sizeof(mqtt_buff)).find(password) == std::string::npos );
    }
}

// CONNECT had no will, so other clients had no way to learn that a device
// had gone. One set by kii_set_mqtt_will() goes in each CONNECT.
TEST_CASE( "CONNECT carries the last will" ) {
    char mqtt_buff[1024];
    kii_t kii;
    kii_init(&kii);
    khct::cb::MqttCtx mqtt_ctx;
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    mqtt_ctx.set_buff(mqtt_buff, sizeof(mqtt_buff));
    kii._keep_alive_interval = 300;
    // A receive timeout below the keep-alive, which kmqtt needs to connect.
    mqtt_ctx.set_to_recv(15);
    std::string sent;
    mqtt_ctx.on_send = [&sent](void*, const char* buffer, size_t length, size_t* out_sent_length) {
        sent.append(buffer, length);
        *out_sent_length = length;
        return EBISU_SOCK_OK;
    };

    mqtt_state_t state;
    _init_mqtt_state(&kii, &state);
    strcpy(state.endpoint.topic, "dummyTopic");
    strcpy(state.endpoint.username, "dummyUser");
    strcpy(state.endpoint.password, "dummyPassword");
    const char message[] = { 'g', 'o', 'n', 'e', '\0', '!' };
    kii_mqtt_will_t will = { "th/1/status", message, sizeof(message), KII_MQTT_QOS_1, true };

    auto connect = [&state, &sent, &mqtt_ctx]() {
        // A connection the last call left up ends first, as RECONNECT ends
        // it.
        _mqtt_state_reconnect(&state);
        sent.clear();
        connect_accepted(&state, mqtt_ctx);
    };

    SECTION("byte for byte, after the client identifier") {
        REQUIRE( kii_set_mqtt_will(&kii, &will) == KII_ERR_OK );
        connect();
        CHECK( state.info.task_state == KII_MQTT_ST_RECV_SUBACK );
        const std::string payload = std::string("\x00\x0a" "dummyTopic", 12) +
            std::string("\x00\x0b" "th/1/status", 13) +
            std::string("\x00\x06" "gone\0!", 8) +
            std::string("\x00\x09" "dummyUser" "\x00\x0d" "dummyPassword", 26);
        // Username, password, will retain, will QoS 1, will, clean session.
        const std::string expected = std::string("\x10\x45" "\x00\x04" "MQTT" "\x04" "\xee" "\x01\x2c", 12) +
            payload;
        CHECK( sent == expected );
    }

    SECTION("with its QoS and retain flags in CONNECT's flags") {
        const struct { kii_mqtt_qos_t qos; bool retain; bool clean; unsigned char flags; } cases[] = {
            { KII_MQTT_QOS_0, false, true, 0xc6 },
            { KII_MQTT_QOS_1, false, true, 0xce },
            { KII_MQTT_QOS_0, true, true, 0xe6 },
            { KII_MQTT_QOS_1, true, false, 0xec },
        };
        for (const auto& c : cases) {
            INFO( "qos " << c.qos << ", retain " << c.retain << ", clean " << c.clean );
            will.qos = c.qos;
            will.retain = c.retain;
            kii_set_mqtt_clean_session(&kii, c.clean);
            REQUIRE( kii_set_mqtt_will(&kii, &will) == KII_ERR_OK );
            connect();
            REQUIRE( sent.size() > 9 );
            CHECK( (unsigned char)sent[9] == c.flags );
        }
    }

    SECTION("none, as by default") {
        REQUIRE( kii_set_mqtt_will(&kii, &will) == KII_ERR_OK );
        REQUIRE( kii_set_mqtt_will(&kii, NULL) == KII_ERR_OK );
        connect();
        REQUIRE( sent.size() > 9 );
        CHECK( (unsigned char)sent[9] == 0xc2 );
        CHECK( sent.find("th/1/status") == std::string::npos );
    }

    SECTION("an empty message") {
        kii_mqtt_will_t empty = { "t", NULL, 0, KII_MQTT_QOS_0, false };
        REQUIRE( kii_set_mqtt_will(&kii, &empty) == KII_ERR_OK );
        connect();
        CHECK( sent.find(std::string("\x00\x01" "t" "\x00\x00" "\x00\x09" "dummyUser", 16)) != std::string::npos );
    }

    // 57 bytes for CONNECT without it, and 4 more for each length, the topic
    // and the message.
    SECTION("in the buffer CONNECT needs") {
        REQUIRE( kii_set_mqtt_will(&kii, &will) == KII_ERR_OK );
        const size_t needed = 57 + 4 + strlen(will.topic) + will.message_length;
        mqtt_ctx.set_buff(mqtt_buff, needed);
        connect();
        CHECK( state.info.task_state == KII_MQTT_ST_RECV_SUBACK );
        mqtt_ctx.set_buff(mqtt_buff, needed - 1);
        connect();
        CHECK( state.info.task_state == KII_MQTT_ST_ERR_EXIT );
        CHECK( state.info.error == KII_MQTT_ERR_INSUFFICIENT_BUFF );
        CHECK( sent.empty() );
    }

    SECTION("that CONNECT can carry, or none is set") {
        REQUIRE( kii_set_mqtt_will(&kii, &will) == KII_ERR_OK );
        const std::string long_topic(65536, 't');
        kii_mqtt_will_t too_long = will;
        too_long.topic = long_topic.c_str();
        CHECK( kii_set_mqtt_will(&kii, &too_long) == KII_ERR_TOO_LARGE_DATA );
        too_long = will;
        too_long.message_length = 65536;
        CHECK( kii_set_mqtt_will(&kii, &too_long) == KII_ERR_TOO_LARGE_DATA );
        kii_mqtt_will_t bad = will;
        bad.topic = NULL;
        CHECK( kii_set_mqtt_will(&kii, &bad) == KII_ERR_FAIL );
        bad = will;
        bad.message = NULL;
        CHECK( kii_set_mqtt_will(&kii, &bad) == KII_ERR_FAIL );
        bad = will;
        bad.qos = (kii_mqtt_qos_t)2;
        CHECK( kii_set_mqtt_will(&kii, &bad) == KII_ERR_FAIL );
        // A topic a message can't be published on, as kii_mqtt_publish()
        // turns away: a filter's wildcard, or none at all.
        bad = will;
        bad.topic = "devices/+/gone";
        CHECK( kii_set_mqtt_will(&kii, &bad) == KII_ERR_FAIL );
        bad.topic = "";
        CHECK( kii_set_mqtt_will(&kii, &bad) == KII_ERR_FAIL );
        CHECK( kii._mqtt_will == &will );
    }
}

TEST_CASE( "kii_enable_insecure_mqtt test" ) {
    const size_t kii_buff_size = 1024;
    char kii_buff[kii_buff_size];
    const size_t mqtt_buff_size = 1024;
    char mqtt_buff[mqtt_buff_size];

    kii_t kii;
    kii_init(&kii);
    khct::cb::MqttCtx mqtt_ctx;
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    kii_set_site(&kii, "api.kii.com");
    kii_set_app_id(&kii, "dummyAppID");
    kii_set_buff(&kii, kii_buff, kii_buff_size);
    mqtt_ctx.set_buff(mqtt_buff, mqtt_buff_size);
    kii._keep_alive_interval = 300;
    // A receive timeout below the keep-alive, which kmqtt needs to connect.
    mqtt_ctx.set_to_recv(15);

    khct::cb::HttpCtx http_ctx;
    kii_set_http(&kii, http_ctx.http());

    kii_set_system(&kii, khct::cb::delay_only_system());
    mqtt_ctx.set_system(khct::cb::delay_only_system());

    khct::cb::PushCtx push_ctx;
    kii_set_cb_mqtt_message(&kii, khct::cb::cb_push, &push_ctx);

    REQUIRE(kii._insecure_http == false);
    REQUIRE(kii._insecure_mqtt == false);
    kii_enable_insecure_mqtt(&kii, true);
    REQUIRE(kii._insecure_http == false);
    REQUIRE(kii._insecure_mqtt == true);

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
            CHECK( length > strlen(req_line) );
            CHECK( strncmp(buffer, req_line, strlen(req_line)) == 0 );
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
    CHECK( state.info.task_state == KII_MQTT_ST_SOCK_CONNECT );
    CHECK( state.info.error == KII_MQTT_ERR_OK );
    CHECK( strcmp(state.endpoint.username, "dummyUser") == 0 );
    CHECK( strcmp(state.endpoint.password, "dummyPassword") == 0 );
    CHECK( strcmp(state.endpoint.topic, "dummyTopic") == 0 );
    CHECK( strcmp(state.endpoint.host, "jp-mqtt-dummy.kii.com") == 0 );
    CHECK( state.endpoint.port_tcp == 1883 );
    CHECK( state.endpoint.port_ssl == 8883 );
    CHECK( state.endpoint.ttl == 2147483647 );
    CHECK( call_connect == 1 );
    // The head, in one send.
    CHECK( call_send == 1 );
    CHECK( call_recv >= 1 );
    CHECK( call_close == 1 );

    call_connect = 0;
    mqtt_ctx.on_connect = [=, &call_connect](void* socket_context, const char* host, uint16_t port) {
        const char* exp_host = "jp-mqtt-dummy.kii.com";
        ++call_connect;
        REQUIRE( strlen(host) == strlen(exp_host) );
        REQUIRE( strncmp(host, exp_host, strlen(exp_host)) == 0 );
        REQUIRE( port == 1883 );
        return EBISU_SOCK_OK;
    };

    // CONNECT, and CONNACK accepting it, in the same step.
    socket_defaults(mqtt_ctx);
    serve_bytes(mqtt_ctx, connack_accepted);
    _mqtt_state_sock_connect(&state);
    REQUIRE( state.info.task_state == KII_MQTT_ST_RECV_SUBACK );
    REQUIRE( state.info.error == KII_MQTT_ERR_OK );
    REQUIRE( call_connect == 1 );
}

// Stands in for the platform's task creation: records the call and returns
// the result the test chose.
struct TaskCreateCtx {
    ebisu_task_code_t result;
    int calls;
    std::string name;
    void* entry_param;
    EBISU_TASK_ENTRY entry;
};

static ebisu_task_code_t mock_task_create(const char* name, EBISU_TASK_ENTRY entry, void* entry_param, void* userdata)
{
    TaskCreateCtx* ctx = (TaskCreateCtx*)userdata;
    ++ctx->calls;
    ctx->name = name;
    ctx->entry_param = entry_param;
    ctx->entry = entry;
    return ctx->result;
}

// The task-create callback is what starts the MQTT task, so its result is
// whether push is running. kii_start_push_task() ignored it and returned
// KII_ERR_OK even when no task had been created, and called through the
// callback without checking that one had been set.
// The task subscribed at QoS 0 with a clean session, and read every PUBLISH
// as QoS 0's. It now subscribes at the QoS set, acknowledges a QoS 1 message
// with PUBACK, asks the broker to keep its session if told to, and takes the
// messages such a broker sends before SUBACK.
TEST_CASE( "QoS 1 and a session the broker keeps" ) {
    char mqtt_buff[256];
    kii_t kii;
    kii_init(&kii);
    khct::cb::MqttCtx mqtt_ctx;
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    mqtt_ctx.set_buff(mqtt_buff, sizeof(mqtt_buff));
    kii._keep_alive_interval = 300;
    // A receive timeout below the keep-alive, which kmqtt needs to connect.
    mqtt_ctx.set_to_recv(15);
    kii_set_system(&kii, khct::cb::delay_only_system());
    mqtt_ctx.set_system(khct::cb::delay_only_system());

    // What was sent, and what had been when the push callback was called.
    std::string sent;
    bool send_ok = true;
    mqtt_ctx.on_send = [&sent, &send_ok](void*, const char* buffer, size_t length, size_t* out_sent_length) {
        if (!send_ok) {
            return EBISU_SOCK_FAIL;
        }
        sent.append(buffer, length);
        *out_sent_length = length;
        return EBISU_SOCK_OK;
    };
    std::vector<std::string> pushed;
    std::vector<kii_mqtt_qos_t> pushed_qos;
    std::vector<std::string> sent_at_push;
    khct::cb::PushCtx push_ctx;
    push_ctx.on_push = [&pushed, &pushed_qos, &sent_at_push, &sent](const kii_mqtt_message_t* message) {
        pushed.push_back(std::string(message->payload, message->payload_length));
        pushed_qos.push_back(message->qos);
        sent_at_push.push_back(sent);
    };
    kii_set_cb_mqtt_message(&kii, khct::cb::cb_push, &push_ctx);

    mqtt_state_t state;
    _init_mqtt_state(&kii, &state);
    strcpy(state.endpoint.topic, "dummyTopic");
    strcpy(state.endpoint.username, "dummyUser");
    strcpy(state.endpoint.password, "dummyPassword");
    size_t served = 0;

    const std::string puback_7("\x40\x02\x00\x07", 4);

    // CONNECT's flags come after the fixed header, of 2 bytes here, and the
    // protocol name, whose length is in its second byte, and level.
    auto connect_flags = [&sent]() {
        REQUIRE( sent.size() > 4 );
        const size_t at = 2 + 2 + (unsigned char)sent[3] + 1;
        REQUIRE( sent.size() > at );
        return (unsigned char)sent[at];
    };

    SECTION("CONNECT asks for a clean session by default") {
        CHECK( kii._mqtt_clean_session == true );
        connect_accepted(&state, mqtt_ctx);
        CHECK( connect_flags() == 0xc2 );
    }

    SECTION("CONNECT asks the broker to keep the session when told to") {
        kii_set_mqtt_clean_session(&kii, false);
        connect_accepted(&state, mqtt_ctx);
        CHECK( connect_flags() == 0xc0 );
    }

    SECTION("SUBSCRIBE asks for QoS 0 by default, and QoS 1 when set") {
        CHECK( kii._mqtt_qos == KII_MQTT_QOS_0 );
        // A SUBACK for each, read in the same step.
        serve_bytes(mqtt_ctx, suback_qos0 + suback_qos0);
        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_SUBACK);
        _mqtt_state_recv_suback(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECV_READY );
        REQUIRE_FALSE( sent.empty() );
        CHECK( sent.back() == 0x00 );

        sent.clear();
        kii_set_mqtt_qos(&kii, KII_MQTT_QOS_1);
        _mqtt_state_recv_suback(&state);
        REQUIRE_FALSE( sent.empty() );
        CHECK( sent.back() == 0x01 );
    }

    SECTION("a SUBACK granting QoS 1 is a subscription") {
        kii_set_mqtt_qos(&kii, KII_MQTT_QOS_1);
        serve_stream(mqtt_ctx, std::string("\x90\x03\x00\x01\x01", 5), served);
        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_SUBACK);
        _mqtt_state_recv_suback(&state);
        CHECK( state.info.task_state == KII_MQTT_ST_RECV_READY );
    }

    SECTION("a QoS 1 message is handed over, then acknowledged") {
        const std::string packet = publish_qos1_packet("dummyTopic", 7, "{\"a\":1}");
        serve_stream(mqtt_ctx, packet, served);
        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        _mqtt_state_recv_ready(&state);
        CHECK( state.info.task_state == KII_MQTT_ST_RECV_READY );
        // The body alone, without the packet identifier.
        REQUIRE( pushed.size() == 1 );
        CHECK( pushed_qos[0] == KII_MQTT_QOS_1 );
        CHECK( pushed[0] == "{\"a\":1}" );
        CHECK( sent_at_push[0].empty() );
        CHECK( sent == puback_7 );
        CHECK( served == packet.size() );
    }

    SECTION("a QoS 1 message sent again with DUP is handed over and acknowledged again") {
        const std::string packet = publish_qos1_packet("dummyTopic", 7, "{}") +
            publish_qos1_packet("dummyTopic", 7, "{}", 0x3a);
        serve_stream(mqtt_ctx, packet, served);
        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        for (int i = 0; i < 2; ++i) {
            _mqtt_state_recv_ready(&state);
            REQUIRE( state.info.task_state == KII_MQTT_ST_RECV_READY );
        }
        CHECK( pushed.size() == 2 );
        CHECK( sent == puback_7 + puback_7 );
    }

    SECTION("a QoS 0 message isn't acknowledged") {
        kii_set_mqtt_qos(&kii, KII_MQTT_QOS_1);
        serve_stream(mqtt_ctx, publish_packet("dummyTopic", "{}"), served);
        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        _mqtt_state_recv_ready(&state);
        REQUIRE( pushed.size() == 1 );
        CHECK( pushed_qos[0] == KII_MQTT_QOS_0 );
        CHECK( pushed[0] == "{}" );
        CHECK( sent.empty() );
    }

    SECTION("a QoS 1 message too large for the buffer is dropped, and acknowledged") {
        const std::string large = publish_qos1_packet("dummyTopic", 7, std::string(sizeof(mqtt_buff), 'x'));
        const std::string next = publish_qos1_packet("dummyTopic", 8, "{}");
        serve_stream(mqtt_ctx, large + next, served);
        // The size of a message dropped is told as the event's detail.
        std::vector<uint32_t> too_large;
        kii_set_cb_mqtt_event(&kii, [](kii_mqtt_event_t event, uint32_t detail, void* userdata) {
            if (event == KII_MQTT_EVENT_MESSAGE_TOO_LARGE) {
                static_cast<std::vector<uint32_t>*>(userdata)->push_back(detail);
            }
        }, &too_large);
        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        _mqtt_state_recv_ready(&state);
        REQUIRE( too_large.size() == 1 );
        REQUIRE( too_large[0] > sizeof(mqtt_buff) );
        CHECK( state.info.task_state == KII_MQTT_ST_RECV_READY );
        CHECK( pushed.empty() );
        CHECK( sent == puback_7 );
        // Read to its end, and no further.
        CHECK( served == large.size() );

        _mqtt_state_recv_ready(&state);
        CHECK( pushed.size() == 1 );
        CHECK( sent == puback_7 + std::string("\x40\x02\x00\x08", 4) );
        CHECK( served == large.size() + next.size() );
    }

    // Malformed, which MQTT has the client close the connection for.
    SECTION("a QoS 1 message with no room for its packet identifier reconnects, unacknowledged") {
        // The topic's length leaves 1 byte after it, not 2.
        const std::string packet("\x32\x07\x00\x04" "abcd" "\x07", 9);
        serve_stream(mqtt_ctx, packet, served);
        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        _mqtt_state_recv_ready(&state);
        CHECK( state.info.task_state == KII_MQTT_ST_RECONNECT );
        CHECK( pushed.empty() );
        CHECK( sent.empty() );
    }

    SECTION("a QoS 1 message too large for the buffer, with no room for its packet identifier") {
        // A topic as long as the message, which has no room after it.
        std::string packet("\x32", 1);
        const size_t remaining = sizeof(mqtt_buff) + 10;
        packet += (char)(0x80 | (remaining % 128));
        packet += (char)(remaining / 128);
        packet += (char)((remaining - 2) >> 8);
        packet += (char)((remaining - 2) & 0xff);
        packet.append(remaining - 2, 't');
        serve_stream(mqtt_ctx, packet, served);
        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        _mqtt_state_recv_ready(&state);
        CHECK( state.info.task_state == KII_MQTT_ST_RECONNECT );
        CHECK( pushed.empty() );
        CHECK( sent.empty() );
        // Its fixed header and its topic's length, and no more.
        CHECK( served == 3 + 2 );
    }

    SECTION("a PUBACK that can't be sent reconnects") {
        send_ok = false;
        serve_stream(mqtt_ctx, publish_qos1_packet("dummyTopic", 7, "{}"), served);
        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        _mqtt_state_recv_ready(&state);
        CHECK( pushed.size() == 1 );
        CHECK( state.info.task_state == KII_MQTT_ST_RECONNECT );
    }

    SECTION("a QoS 2 message reconnects, unread") {
        serve_stream(mqtt_ctx, publish_qos1_packet("dummyTopic", 7, "{}", 0x34), served);
        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        _mqtt_state_recv_ready(&state);
        // Its fixed header, which says QoS 2, and no more.
        CHECK( served == 2 );
        CHECK( state.info.task_state == KII_MQTT_ST_RECONNECT );
        CHECK( pushed.empty() );
        CHECK( sent.empty() );
    }

    // A broker that kept the session sends what it kept for the subscription,
    // which may come before SUBACK. The task took any packet but SUBACK for a
    // failure, and reconnected, to be sent the same again.
    SECTION("messages before SUBACK are taken, then SUBACK") {
        kii_set_mqtt_qos(&kii, KII_MQTT_QOS_1);
        const std::string suback("\x90\x03\x00\x01\x01", 5);
        serve_stream(mqtt_ctx, publish_qos1_packet("dummyTopic", 7, "{\"kept\":1}") +
                publish_packet("dummyTopic", "{\"kept\":2}") + suback, served);
        // One step: SUBSCRIBE, then each packet up to SUBACK.
        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_SUBACK);
        _mqtt_state_recv_suback(&state);
        CHECK( state.info.task_state == KII_MQTT_ST_RECV_READY );
        CHECK( pushed == std::vector<std::string>({ "{\"kept\":1}", "{\"kept\":2}" }) );
        // SUBSCRIBE at QoS 1, then the PUBACK of the message at QoS 1.
        const std::string subscribe("\x82\x0f\x00\x01\x00\x0a" "dummyTopic" "\x01", 17);
        CHECK( sent == subscribe + puback_7 );
    }

    SECTION("a message before SUBACK that is cut off reconnects") {
        const std::string packet = publish_qos1_packet("dummyTopic", 7, "{}");
        serve_stream(mqtt_ctx, packet.substr(0, packet.size() - 1), served);
        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_SUBACK);
        _mqtt_state_recv_suback(&state);
        CHECK( state.info.task_state == KII_MQTT_ST_RECONNECT );
        CHECK( pushed.empty() );
    }
}

// The task waits a second after a message dropped as too large for the
// buffer, as it did when it read messages itself, and not after the next one,
// which fits.
TEST_CASE( "The task waits after a message it dropped, and only after it" ) {
    char mqtt_buff[64];
    kii_t kii;
    kii_init(&kii);
    khct::cb::MqttCtx mqtt_ctx;
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    mqtt_ctx.set_buff(mqtt_buff, sizeof(mqtt_buff));
    // The task's waits, apart from kmqtt's, which has a system of its own.
    std::vector<uint32_t> delays;
    khct::cb::SystemCtx sys;
    sys.ops.monotonic_ms = nullptr;
    sys.on_delay_ms = [&delays](uint32_t ms) { delays.push_back(ms); };
    kii_set_system(&kii, sys.system());
    mqtt_ctx.set_system(khct::cb::delay_only_system());
    std::vector<std::string> pushed;
    khct::cb::PushCtx push_ctx;
    push_ctx.on_push = [&pushed](const kii_mqtt_message_t* message) {
        pushed.push_back(std::string(message->payload, message->payload_length));
    };
    kii_set_cb_mqtt_message(&kii, khct::cb::cb_push, &push_ctx);

    mqtt_state_t state;
    _init_mqtt_state(&kii, &state);
    size_t served = 0;
    serve_stream(mqtt_ctx, publish_packet("dummyTopic", std::string(sizeof(mqtt_buff), 'x')) +
            publish_packet("dummyTopic", "{}"), served);
    as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);

    // Without a clock, the wait counts for the time the connection has
    // stayed subscribed, as the client's own do.
    state.subscribed_time_ms = 0;
    _mqtt_state_recv_ready(&state);
    CHECK( pushed.empty() );
    CHECK( delays == std::vector<uint32_t>{ 1000 } );
    CHECK( state.subscribed_time_ms >= 1000 );
    const uint32_t after_drop = state.subscribed_time_ms;
    _mqtt_state_recv_ready(&state);
    CHECK( pushed == std::vector<std::string>{ "{}" } );
    CHECK( delays == std::vector<uint32_t>{ 1000 } );
    CHECK( state.subscribed_time_ms - after_drop < 1000 );
    CHECK( state.info.task_state == KII_MQTT_ST_RECV_READY );
}

TEST_CASE( "kii_start_push_task reports a task it could not create" ) {
    char buff[64];
    kii_t kii;
    kii_init(&kii);
    khct::set_push_needs(&kii, buff, sizeof(buff));

    SECTION("task created") {
        TaskCreateCtx ctx = { EBISU_TASK_OK, 0 };
        khct::cb::SystemCtx kii_sys;
        kii_sys.on_task_create = [&](const char* name, EBISU_TASK_ENTRY entry, void* entry_param) {
            return mock_task_create(name, entry, entry_param, &ctx);
        };
        kii_set_system(&kii, kii_sys.system());
        CHECK( kii_start_push_task(&kii, 300) == KII_ERR_OK );
        CHECK( ctx.calls == 1 );
        CHECK( ctx.name == KII_TASK_NAME_MQTT );
        CHECK( ctx.entry_param == &kii );
    }

    SECTION("task not created") {
        TaskCreateCtx ctx = { EBISU_TASK_FAIL, 0 };
        khct::cb::SystemCtx kii_sys;
        kii_sys.on_task_create = [&](const char* name, EBISU_TASK_ENTRY entry, void* entry_param) {
            return mock_task_create(name, entry, entry_param, &ctx);
        };
        kii_set_system(&kii, kii_sys.system());
        CHECK( kii_start_push_task(&kii, 300) == KII_ERR_CREATE_TASK );
        CHECK( ctx.calls == 1 );
    }

    SECTION("no task-create callback") {
        CHECK( kii_start_push_task(&kii, 300) == KII_ERR_CREATE_TASK );
    }
}

// The task uses all of this without checking, so one left out crashed it
// whenever it got there, after kii_start_push_task() had returned KII_ERR_OK.
TEST_CASE( "kii_start_push_task needs what the task uses" ) {
    char buff[64];
    kii_t kii;
    kii_init(&kii);
    khct::set_push_needs(&kii, buff, sizeof(buff));
    khct::cb::MqttCtx mqtt_ctx;
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    TaskCreateCtx ctx = { EBISU_TASK_OK, 0 };
    khct::cb::SystemCtx kii_sys;
    kii_sys.on_task_create = [&](const char* name, EBISU_TASK_ENTRY entry, void* entry_param) {
        return mock_task_create(name, entry, entry_param, &ctx);
    };
    kii_set_system(&kii, kii_sys.system());
    mqtt_ctx.set_system(kii_sys.system());
    khct::cb::HttpCtx http_ctx;
    kii_set_http(&kii, http_ctx.http());

    const struct {
        const char* left_out;
        std::function<void()> unset;
    } cases[] = {
        { "delay", [&] { kii_sys.ops.delay_ms = NULL; } },
        // What the HTTP client needs of its own, such as khc's socket, is
        // the client's to check, as it does for each request.
        { "HTTP client", [&] { kii_set_http(&kii, NULL); } },
        { "HTTP client's perform", [&] { http_ctx.http_ops.perform = NULL; } },
        // Likewise what the MQTT client needs of its own, such as kmqtt's
        // socket and buffer, as it connects.
        { "MQTT client", [&] { kii_set_mqtt(&kii, NULL); } },
        { "MQTT client's connect", [&] { mqtt_ctx.mqtt_ops.connect = NULL; } },
        { "MQTT client's subscribe", [&] { mqtt_ctx.mqtt_ops.subscribe = NULL; } },
        { "MQTT client's publish", [&] { mqtt_ctx.mqtt_ops.publish = NULL; } },
        { "MQTT client's wait", [&] { mqtt_ctx.mqtt_ops.wait = NULL; } },
        { "MQTT client's disconnect", [&] { mqtt_ctx.mqtt_ops.disconnect = NULL; } },
        { "MQTT client's operations", [&] { mqtt_ctx.kmqtt.base.ops = nullptr; } },
        { "buffer", [&] { kii_set_buff(&kii, NULL, 0); } },
        { "message callback", [&] { kii_set_cb_mqtt_message(&kii, NULL, NULL); } },
    };
    const kii_t complete = kii;
    const ebisu_system_ops_t sys_ops = kii_sys.ops;
    const ebisu_http_ops_t http_ops = http_ctx.http_ops;
    const ebisu_mqtt_ops_t mqtt_ops = mqtt_ctx.mqtt_ops;
    for (const auto& c : cases) {
        INFO("left out " << c.left_out);
        c.unset();
        CHECK( kii_start_push_task(&kii, 300) == KII_ERR_FAIL );
        CHECK( ctx.calls == 0 );
        kii = complete;
        kii_sys.ops = sys_ops;
        http_ctx.http_ops = http_ops;
        mqtt_ctx.mqtt_ops = mqtt_ops;
        mqtt_ctx.kmqtt.base.ops = &mqtt_ctx.mqtt_ops;
    }

    CHECK( kii_start_push_task(&kii, 300) == KII_ERR_OK );
    CHECK( ctx.calls == 1 );
}

static bool stop_task(void*, void*) {
    return false;
}

struct RestartCtx {
    kii_t* kii;
    kii_code_t result;
};

static void restart_on_exit(void*, void* userdata) {
    RestartCtx* ctx = (RestartCtx*)userdata;
    ctx->result = kii_start_push_task(ctx->kii, 300);
}

// A second task would share the first's sockets and buffers. Its exit is where
// an application gets to start it again.
TEST_CASE( "kii_start_push_task refuses while its task is running" ) {
    char buff[64];
    kii_t kii;
    kii_init(&kii);
    khct::set_push_needs(&kii, buff, sizeof(buff));
    kii_set_cb_task_continue(&kii, stop_task, NULL);
    TaskCreateCtx ctx = { EBISU_TASK_OK, 0 };
    khct::cb::SystemCtx kii_sys;
    kii_sys.on_task_create = [&](const char* name, EBISU_TASK_ENTRY entry, void* entry_param) {
        return mock_task_create(name, entry, entry_param, &ctx);
    };
    kii_set_system(&kii, kii_sys.system());

    SECTION("until it has ended") {
        REQUIRE( kii_start_push_task(&kii, 300) == KII_ERR_OK );

        CHECK( kii_start_push_task(&kii, 60) == KII_ERR_FAIL );
        CHECK( ctx.calls == 1 );
        CHECK( kii._keep_alive_interval == 300 );

        ctx.entry(ctx.entry_param);
        CHECK( kii_start_push_task(&kii, 60) == KII_ERR_OK );
        CHECK( ctx.calls == 2 );
        CHECK( kii._keep_alive_interval == 60 );
    }

    SECTION("but not from its exit callback") {
        RestartCtx restart = { &kii, KII_ERR_FAIL };
        kii_set_cb_task_exit(&kii, restart_on_exit, &restart);
        REQUIRE( kii_start_push_task(&kii, 300) == KII_ERR_OK );

        ctx.entry(ctx.entry_param);
        CHECK( restart.result == KII_ERR_OK );
        CHECK( ctx.calls == 2 );
    }

    SECTION("but not after a task that could not be created") {
        ctx.result = EBISU_TASK_FAIL;
        REQUIRE( kii_start_push_task(&kii, 300) == KII_ERR_CREATE_TASK );

        ctx.result = EBISU_TASK_OK;
        CHECK( kii_start_push_task(&kii, 300) == KII_ERR_OK );
    }

    SECTION("but not after kii_init()") {
        REQUIRE( kii_start_push_task(&kii, 300) == KII_ERR_OK );

        kii_init(&kii);
        CHECK( kii._push_task_running == false );
    }
}

// A 200 response to the MQTT endpoint request with the given ports and TTL.
static std::string mqtt_endpoint_response(
        const std::string& port_tcp,
        const std::string& port_ssl,
        const std::string& ttl)
{
    const std::string body =
        "{"
        "\"installationID\" : \"dummyInstallationID\","
        "\"username\" : \"dummyUser\","
        "\"password\" : \"dummyPassword\","
        "\"mqttTopic\" : \"dummyTopic\","
        "\"host\" : \"jp-mqtt-dummy.kii.com\","
        "\"portTCP\" : " + port_tcp + ","
        "\"portSSL\" : " + port_ssl + ","
        "\"X-MQTT-TTL\" : " + ttl +
        "}";
    return
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: application/vnd.kii.MQTTEndpointResponse+json;charset=UTF-8\r\n"
        "Content-Length: " + std::to_string(body.length()) + "\r\n"
        "Connection: Close\r\n"
        "\r\n" + body;
}

// jkii reads the ports as int32_t and the TTL as int64_t, and kii keeps them as
// uint16_t and uint32_t. A value that does not fit is a response kii cannot
// use, as one jkii cannot read already was, rather than one to wrap around: a
// port of -1 became 4294967295.
TEST_CASE( "MQTT endpoint values out of range" ) {
    const size_t kii_buff_size = 1024;
    char kii_buff[kii_buff_size];

    kii_t kii;
    kii_init(&kii);
    kii_set_site(&kii, "api.kii.com");
    kii_set_app_id(&kii, "dummyAppID");
    kii_set_buff(&kii, kii_buff, kii_buff_size);

    khct::cb::HttpCtx http_ctx;
    kii_set_http(&kii, http_ctx.http());
    kii_set_system(&kii, khct::cb::delay_only_system());

    http_ctx.on_connect = [](void* socket_context, const char* host, uint16_t port) {
        return EBISU_SOCK_OK;
    };
    http_ctx.on_send = [](void* socket_context, const char* buffer, size_t length, size_t* out_sent_length) {
        *out_sent_length = length;
        return EBISU_SOCK_OK;
    };
    http_ctx.on_close = [](void* socket_ctx) {
        return EBISU_SOCK_OK;
    };

    const struct {
        const char* port_tcp;
        const char* port_ssl;
        const char* ttl;
        bool ok;
    } cases[] = {
        { "1883", "8883", "2147483647", true },
        { "0", "65535", "0", true },
        { "-1", "8883", "2147483647", false },
        { "1883", "-1", "2147483647", false },
        { "65536", "8883", "2147483647", false },
        { "1883", "65536", "2147483647", false },
        { "1883", "4294967297", "2147483647", false },
        { "1883", "8883", "-1", false },
        { "1883", "8883", "4294967295", true },
        { "1883", "8883", "4294967296", false },
        { "1883", "8883", "9223372036854775808", false },
    };

    for (const auto& c : cases) {
        INFO("portTCP " << c.port_tcp << ", portSSL " << c.port_ssl
                << ", X-MQTT-TTL " << c.ttl);
        std::stringstream ss;
        ss << mqtt_endpoint_response(c.port_tcp, c.port_ssl, c.ttl);
        http_ctx.on_recv = [&ss](void* socket_context, char* buffer, size_t length_to_read, size_t* out_actual_length) {
            *out_actual_length = ss.read(buffer, length_to_read).gcount();
            return EBISU_SOCK_OK;
        };

        mqtt_state_t state;
        _init_mqtt_state(&kii, &state);
        state.info.task_state = KII_MQTT_ST_GET_ENDPOINT;
        strcpy(state.ins_id.id, "dummyInstallationID");
        _mqtt_state_get_endpoint(&state);
        if (c.ok) {
            CHECK( state.info.task_state == KII_MQTT_ST_SOCK_CONNECT );
            CHECK( state.info.error == KII_MQTT_ERR_OK );
            CHECK( std::to_string(state.endpoint.port_tcp) == c.port_tcp );
            CHECK( std::to_string(state.endpoint.port_ssl) == c.port_ssl );
            CHECK( std::to_string(state.endpoint.ttl) == c.ttl );
        } else {
            CHECK( state.info.task_state == KII_MQTT_ST_ERR_EXIT );
            CHECK( state.info.error == KII_MQTT_ERR_GET_ENDPOINT );
        }
    }
}

// kii_mqtt_endpoint_t::ttl is obsolete, to be ignored, and nothing of kii's
// uses it. But an endpoint without it in the response was one kii couldn't
// read, so the day the service stops sending it, no thing would connect.
TEST_CASE( "An MQTT endpoint without the obsolete TTL is an endpoint" ) {
    char kii_buff[1024];
    kii_t kii;
    kii_init(&kii);
    kii_set_site(&kii, "api.kii.com");
    kii_set_app_id(&kii, "dummyAppID");
    kii_set_buff(&kii, kii_buff, sizeof(kii_buff));
    khct::cb::HttpCtx http_ctx;
    kii_set_http(&kii, http_ctx.http());
    http_ctx.on_connect = [](void*, const char*, uint16_t) { return EBISU_SOCK_OK; };
    http_ctx.on_send = [](void*, const char*, size_t length, size_t* out_sent_length) {
        *out_sent_length = length;
        return EBISU_SOCK_OK;
    };
    http_ctx.on_close = [](void*) { return EBISU_SOCK_OK; };
    std::string resp;
    size_t resp_pos = 0;
    http_ctx.on_recv = [&](void*, char* buffer, size_t length_to_read, size_t* out_actual_length) {
        *out_actual_length = resp.copy(buffer, length_to_read, resp_pos);
        resp_pos += *out_actual_length;
        return EBISU_SOCK_OK;
    };
    auto get = [&](const std::string& body, kii_mqtt_endpoint_t* endpoint) {
        resp = "HTTP/1.1 200 OK\r\nContent-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
        resp_pos = 0;
        memset(endpoint, 0xff, sizeof(*endpoint));
        return kii_get_mqtt_endpoint(&kii, "dummyInstallationID", endpoint);
    };
    const std::string rest =
        "\"username\":\"user\",\"password\":\"pass\",\"mqttTopic\":\"topic\","
        "\"host\":\"mqtt.example.com\",\"portTCP\":1883,\"portSSL\":8883";
    kii_mqtt_endpoint_t endpoint;

    SECTION("with a TTL of 0") {
        REQUIRE( get("{" + rest + "}", &endpoint) == KII_ERR_OK );
        CHECK( std::string(endpoint.username) == "user" );
        CHECK( std::string(endpoint.password) == "pass" );
        CHECK( std::string(endpoint.topic) == "topic" );
        CHECK( std::string(endpoint.host) == "mqtt.example.com" );
        CHECK( endpoint.port_tcp == 1883 );
        CHECK( endpoint.port_ssl == 8883 );
        CHECK( endpoint.ttl == 0 );
    }
    SECTION("and one with it has it, as before") {
        REQUIRE( get("{" + rest + ",\"X-MQTT-TTL\":3600}", &endpoint) == KII_ERR_OK );
        CHECK( endpoint.ttl == 3600 );
    }
    SECTION("but not without anything else") {
        CHECK( get("{\"username\":\"user\",\"password\":\"pass\",\"mqttTopic\":\"topic\","
                    "\"portTCP\":1883,\"portSSL\":8883}", &endpoint) == KII_ERR_PARSE_JSON );
        CHECK( get("{\"username\":\"user\",\"password\":\"pass\",\"mqttTopic\":\"topic\","
                    "\"host\":\"mqtt.example.com\",\"portTCP\":1883}", &endpoint) == KII_ERR_PARSE_JSON );
    }
    SECTION("nor with a TTL that isn't one") {
        CHECK( get("{" + rest + ",\"X-MQTT-TTL\":\"soon\"}", &endpoint) == KII_ERR_PARSE_JSON );
        CHECK( get("{" + rest + ",\"X-MQTT-TTL\":-1}", &endpoint) == KII_ERR_PARSE_JSON );
    }
}

static ebisu_task_code_t count_task_create(const char* name, EBISU_TASK_ENTRY entry, void* entry_param, void* userdata)
{
    ++*(int*)userdata;
    return EBISU_TASK_OK;
}

// CONNECT carries the keep-alive in 16 bits, and it was written there with no
// check, so 70000 reached the broker as 4464 while the task pinged every 70000
// seconds, and the broker dropped the connection in between.
TEST_CASE( "MQTT keep-alive interval range" ) {
    char buff[1024];
    char mqtt_buff[1024];

    kii_t kii;
    kii_init(&kii);
    khct::set_push_needs(&kii, buff, sizeof(buff));
    // A receive timeout below any keep-alive but 1.
    khct::cb::MqttCtx mqtt_ctx(1);
    mqtt_ctx.set_buff(mqtt_buff, sizeof(mqtt_buff));
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    int call_task_create = 0;
    khct::cb::SystemCtx kii_sys;
    kii_sys.on_task_create = [&](const char* name, EBISU_TASK_ENTRY entry, void* entry_param) {
        return count_task_create(name, entry, entry_param, &call_task_create);
    };
    kii_set_system(&kii, kii_sys.system());
    mqtt_ctx.set_system(kii_sys.system());

    std::string sent;
    mqtt_ctx.on_send = [&sent](void* socket_context, const char* buffer, size_t length, size_t* out_sent_length) {
        sent.append(buffer, length);
        *out_sent_length = length;
        return EBISU_SOCK_OK;
    };

    SECTION("an interval MQTT can carry is sent as given") {
        const struct {
            uint32_t interval;
            std::string bytes;
        } cases[] = {
            { 0, std::string("\x00\x00", 2) },
            { 300, std::string("\x01\x2c", 2) },
            { 65535, std::string("\xff\xff", 2) },
        };

        for (const auto& c : cases) {
            INFO("keep-alive " << c.interval);
            call_task_create = 0;
            CHECK( kii_start_push_task(&kii, c.interval) == KII_ERR_OK );
            CHECK( call_task_create == 1 );
            // The callback runs no task, which would have said so when it ended.
            kii._push_task_running = false;

            mqtt_state_t state;
            _init_mqtt_state(&kii, &state);
            strcpy(state.endpoint.topic, "dummyTopic");
            strcpy(state.endpoint.username, "dummyUser");
            strcpy(state.endpoint.password, "dummyPassword");
            // A connection the last case left up ends first, as RECONNECT
            // ends it.
            _mqtt_state_reconnect(&state);
            sent.clear();
            connect_accepted(&state, mqtt_ctx);
            REQUIRE( state.info.task_state == KII_MQTT_ST_RECV_SUBACK );
            // After the fixed header, MQTT 3.1.1's protocol name, level and
            // flags.
            REQUIRE( sent.length() > 12 );
            CHECK( sent.substr(10, 2) == c.bytes );
        }
    }

    SECTION("an interval MQTT cannot carry does not start the task") {
        // kii_start_push_task() takes a uint32_t rather than a uint16_t for
        // this: the caller's value arrives whole, to be turned away.
        const uint32_t intervals[] = { 65536, 70000, UINT32_MAX };

        for (uint32_t interval : intervals) {
            INFO("keep-alive " << interval);
            kii._keep_alive_interval = 300;
            call_task_create = 0;
            CHECK( kii_start_push_task(&kii, interval) == KII_ERR_FAIL );
            CHECK( call_task_create == 0 );
            CHECK( kii._keep_alive_interval == 300 );
        }
    }
}

// The receive timeout and the socket are the MQTT client's, which kmqtt checks
// as it connects: kmqtt's suite has the receive timeouts it refuses. The task
// starts whatever they are, and ends when the client refuses them, as it would
// however long the task waited, rather than trying again for ever.
TEST_CASE( "The push task ends when its MQTT client refuses to connect" ) {
    char buff[1024];
    char mqtt_buff[1024];
    kii_t kii;
    kii_init(&kii);
    khct::set_push_needs(&kii, buff, sizeof(buff));
    khct::cb::MqttCtx mqtt_ctx;
    mqtt_ctx.set_buff(mqtt_buff, sizeof(mqtt_buff));
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    int call_task_create = 0;
    khct::cb::SystemCtx sys;
    sys.on_task_create = [&](const char* name, EBISU_TASK_ENTRY entry, void* entry_param) {
        return count_task_create(name, entry, entry_param, &call_task_create);
    };
    kii_set_system(&kii, sys.system());
    mqtt_ctx.set_system(sys.system());
    int connects = 0;
    mqtt_ctx.on_connect = [&connects](void*, const char*, uint16_t) {
        ++connects;
        return EBISU_SOCK_OK;
    };
    kii_mqtt_endpoint_t endpoint;
    memset(&endpoint, 0, sizeof(endpoint));
    strcpy(endpoint.host, "broker.example.com");
    strcpy(endpoint.topic, "devices/1");

    SECTION("a receive timeout that leaves the keep-alive no room") {
        mqtt_ctx.set_to_recv(300);
    }
    SECTION("no receive timeout, with a keep-alive") {
        mqtt_ctx.set_to_recv(0);
    }
    SECTION("a socket without recv") {
        mqtt_ctx.set_to_recv(15);
        mqtt_ctx.ops.recv = NULL;
    }

    REQUIRE( kii_start_mqtt_task_with_endpoint(&kii, &endpoint, 300) == KII_ERR_OK );
    CHECK( call_task_create == 1 );
    // The callback runs no task, which would have said so when it ended.
    kii._push_task_running = false;

    mqtt_state_t state;
    _init_mqtt_state(&kii, &state);
    REQUIRE( state.info.task_state == KII_MQTT_ST_SOCK_CONNECT );
    _mqtt_state_sock_connect(&state);
    CHECK( state.info.task_state == KII_MQTT_ST_ERR_EXIT );
    CHECK( state.info.error == KII_MQTT_ERR_CLIENT );
    CHECK( connects == 0 );
}

// PINGREQ is sent once the keep-alive less the receive timeout has elapsed.
// That was worked out in unsigned int and kept in an int, so a receive timeout
// longer than the keep-alive wrapped round to a time never reached, and no
// PINGREQ was sent. With one as long, the task went to send PINGREQ again
// straight after sending one, before its PINGRESP could be read, and so
// reconnected. A keep-alive of 0, which disables PINGREQ, did the same when
// there was no receive timeout.
TEST_CASE( "MQTT PINGREQ timing" ) {
    kii_t kii;
    kii_init(&kii);
    khct::cb::MqttCtx mqtt_ctx;
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    kii_set_system(&kii, khct::cb::delay_only_system());
    mqtt_ctx.set_system(khct::cb::delay_only_system());

    int call_send = 0;
    mqtt_ctx.on_send = [&call_send](void* socket_context, const char* buffer, size_t length, size_t* out_sent_length) {
        ++call_send;
        REQUIRE( std::string(buffer, length) == std::string("\xc0\x00", 2) );
        *out_sent_length = length;
        return EBISU_SOCK_OK;
    };

    SECTION("after how long") {
        int call_recv = 0;
        mqtt_ctx.on_recv = [&call_recv](void* socket_context, char* buffer, size_t length_to_read, size_t* out_actual_length) {
            ++call_recv;
            return EBISU_SOCK_FAIL; // the receive timed out
        };

        const struct {
            uint16_t keep_alive;
            uint32_t to_recv;
            uint32_t elapsed_ms;
            bool pingreq;
        } cases[] = {
            // Early enough that a receive timing out ends within the keep-alive.
            { 300, 5, 295000, false },
            { 300, 5, 295001, true },
            { 300, 0, 300000, false },
            { 300, 0, 300001, true },
            { 65535, 5, 65530000, false },
            { 65535, 5, 65530001, true },
            // A timeout as long as the keep-alive or longer leaves no time for
            // that, so once the keep-alive is over. Starting the task refuses
            // one, so only one set while the task runs gets here. Sending PINGREQ and reading
            // PINGRESP count as a second, and a keep-alive is at least that, so
            // the PINGRESP is read before PINGREQ is due again.
            { 30, 30, 30000, false },
            { 30, 30, 30001, true },
            { 10, 30, 10000, false },
            { 10, 30, 10001, true },
            { 1, 5, 1000, false },
            { 1, 5, 1001, true },
            { 65535, UINT32_MAX, 65535000, false },
            { 65535, UINT32_MAX, 65535001, true },
            // Never, as keep-alive is disabled.
            { 0, 0, UINT32_MAX, false },
            { 0, 5, UINT32_MAX, false },
        };

        for (const auto& c : cases) {
            INFO("keep-alive " << c.keep_alive << ", receive timeout " << c.to_recv
                    << ", elapsed " << c.elapsed_ms << " ms");
            kii._keep_alive_interval = c.keep_alive;
            mqtt_ctx.set_to_recv(c.to_recv);
            mqtt_state_t state;
            _init_mqtt_state(&kii, &state);
            as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
            mqtt_ctx.kmqtt._elapsed_ms = c.elapsed_ms;
            call_recv = 0;
            call_send = 0;
            _mqtt_state_recv_ready(&state);
            // The client's wait sends PINGREQ, when it is due, rather than
            // receive.
            CHECK( state.info.task_state == KII_MQTT_ST_RECV_READY );
            if (c.pingreq) {
                CHECK( call_send == 1 );
                CHECK( call_recv == 0 );
            } else {
                CHECK( call_send == 0 );
                CHECK( call_recv == 1 );
            }
        }
    }

    // The time elapsed is counted in milliseconds in a uint32_t. A receive
    // timeout of more than 4294967 seconds wrapped round there to much less:
    // 4294968 seconds and the wait after it came to 1.704 seconds, UINT32_MAX
    // seconds and the wait to none at all, so PINGREQ was due far later than
    // it should have been, or never. Counting now stops at UINT32_MAX.
    SECTION("with a receive timeout too long to count in milliseconds") {
        int call_recv = 0;
        mqtt_ctx.on_recv = [&call_recv](void* socket_context, char* buffer, size_t length_to_read, size_t* out_actual_length) {
            ++call_recv;
            return EBISU_SOCK_FAIL; // the receive timed out
        };
        kii._keep_alive_interval = 65535;

        for (uint32_t to_recv : { (uint32_t)4294968, UINT32_MAX }) {
            INFO("receive timeout " << to_recv);
            mqtt_ctx.set_to_recv(to_recv);
            mqtt_state_t state;
            _init_mqtt_state(&kii, &state);
            as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
            call_recv = 0;
            call_send = 0;
            _mqtt_state_recv_ready(&state);
            REQUIRE( state.info.task_state == KII_MQTT_ST_RECV_READY );
            REQUIRE( call_recv == 1 );
            CHECK( mqtt_ctx.kmqtt._elapsed_ms == UINT32_MAX );

            _mqtt_state_recv_ready(&state);
            CHECK( state.info.task_state == KII_MQTT_ST_RECV_READY );
            CHECK( call_send == 1 );
            CHECK( call_recv == 1 );
        }
    }

    // A PUBLISH counts as a whole receive timeout, which stops at UINT32_MAX,
    // and reading it then adds no more rather than wrapping round.
    SECTION("with a message after a receive timeout too long to count") {
        kii._keep_alive_interval = 65535;
        mqtt_ctx.set_to_recv(UINT32_MAX);
        mqtt_state_t state;
        _init_mqtt_state(&kii, &state);
        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);

        size_t served = 0;
        // No MQTT buffer is set, so the message is read and dropped.
        serve_stream(mqtt_ctx, publish_packet("t", "message"), served);
        call_send = 0;
        // The fixed header, then the rest of the message, in one wait.
        _mqtt_state_recv_ready(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECV_READY );
        REQUIRE( served == publish_packet("t", "message").size() );
        CHECK( mqtt_ctx.kmqtt._elapsed_ms == UINT32_MAX );

        _mqtt_state_recv_ready(&state);
        CHECK( state.info.task_state == KII_MQTT_ST_RECV_READY );
        CHECK( call_send == 1 );
    }

    // One PINGREQ after each receive that times out, which is as often as
    // the receive timeout allows, and no reconnecting, for a timeout set
    // while the task runs: starting it refuses one.
    SECTION("with a receive timeout longer than the keep-alive") {
        size_t served = 0;
        kii._keep_alive_interval = 10;
        mqtt_ctx.set_to_recv(30);
        mqtt_state_t state;
        _init_mqtt_state(&kii, &state);
        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);

        for (int i = 1; i <= 3; ++i) {
            INFO("PINGREQ " << i);
            served = 0;
            serve_stream(mqtt_ctx, "", served);
            _mqtt_state_recv_ready(&state);
            REQUIRE( state.info.task_state == KII_MQTT_ST_RECV_READY );
            REQUIRE( call_send == i - 1 );

            // A receive has timed out, so the keep-alive is over: the wait
            // sends PINGREQ.
            _mqtt_state_recv_ready(&state);
            REQUIRE( state.info.task_state == KII_MQTT_ST_RECV_READY );
            REQUIRE( call_send == i );

            // The PINGRESP is read before PINGREQ is due again.
            served = 0;
            serve_stream(mqtt_ctx, std::string("\xd0\x00", 2), served);
            _mqtt_state_recv_ready(&state);
            REQUIRE( state.info.task_state == KII_MQTT_ST_RECV_READY );
            REQUIRE( mqtt_ctx.kmqtt._pingresp_received == true );
            REQUIRE( served == 2 );
        }
    }
}

namespace {

struct ExitCtx {
    // Whether the task is to go on in the state it is about to handle.
    std::function<bool(kii_mqtt_task_state_t)> keep_going;
    int closes = 0;
    bool exited = false;
    int closes_at_exit = -1;
    kii_mqtt_task_info_t exit_info;
};

bool exit_test_continue(void* task_info, void* userdata)
{
    ExitCtx* ctx = (ExitCtx*)userdata;
    kii_mqtt_task_state_t state = ((kii_mqtt_task_info_t*)task_info)->task_state;
    return ctx->keep_going(state);
}

void exit_test_exit(void* task_info, void* userdata)
{
    ExitCtx* ctx = (ExitCtx*)userdata;
    ctx->exited = true;
    ctx->closes_at_exit = ctx->closes;
    ctx->exit_info = *(kii_mqtt_task_info_t*)task_info;
}

std::string http_response(const std::string& status_line, const std::string& body)
{
    return "HTTP/1.1 " + status_line + "\r\n"
        "Content-Length: " + std::to_string(body.size()) + "\r\n"
        "\r\n" + body;
}

// Whether what was sent ends with DISCONNECT.
bool ends_with_disconnect(const std::string& sent)
{
    const std::string disconnect("\xe0\x00", 2);
    return sent.size() >= disconnect.size() &&
        sent.compare(sent.size() - disconnect.size(), disconnect.size(), disconnect) == 0;
}

}

// The task used to leave its MQTT connection open when it ended, discontinued
// or on an error, and the application could not close it: it cannot tell
// whether the task has one open. The task now closes it, before calling the
// exit callback, and only if it is open. On one the broker accepted, it says
// DISCONNECT first, which it never used to. This runs the whole task,
// mqtt_start_task(), as the thread made for it does.
TEST_CASE( "The push task closes its MQTT connection when it ends" ) {
    char buff[1024];
    char mqtt_buff[1024];

    kii_t kii;
    kii_init(&kii);
    khct::cb::MqttCtx mqtt_ctx;
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    kii_set_site(&kii, "api.kii.com");
    kii_set_app_id(&kii, "dummyAppID");
    kii_set_buff(&kii, buff, sizeof(buff));
    mqtt_ctx.set_buff(mqtt_buff, sizeof(mqtt_buff));
    kii_set_system(&kii, khct::cb::delay_only_system());
    mqtt_ctx.set_system(khct::cb::delay_only_system());
    strcpy(kii._author.author_id, "th.1");
    strcpy(kii._author.access_token, "tok");

    // Installing push and getting the endpoint, each on a connection of its
    // own, answered in turn.
    std::deque<std::string> http_responses = {
        http_response("201 Created",
                "{\"installationID\":\"ins.1\",\"installationRegistrationID\":\"reg.1\"}"),
        http_response("200 OK",
                "{\"installationID\":\"ins.1\",\"username\":\"user\",\"password\":\"pass\","
                "\"mqttTopic\":\"topic\",\"host\":\"broker\",\"portTCP\":1883,"
                "\"portSSL\":8883,\"X-MQTT-TTL\":2147483647}"),
    };
    std::string http_resp;
    size_t http_resp_pos = 0;
    khct::cb::HttpCtx http_ctx;
    http_ctx.on_connect = [&](void*, const char*, unsigned int) {
        if (http_responses.empty()) {
            return EBISU_SOCK_FAIL;
        }
        http_resp = http_responses.front();
        http_responses.pop_front();
        http_resp_pos = 0;
        return EBISU_SOCK_OK;
    };
    http_ctx.on_send = [](void*, const char*, size_t length, size_t* out_sent_length) {
        *out_sent_length = length;
        return EBISU_SOCK_OK;
    };
    http_ctx.on_recv = [&http_resp, &http_resp_pos](void*, char* buffer, size_t length_to_read, size_t* out_actual_length) {
        *out_actual_length = http_resp.copy(buffer, length_to_read, http_resp_pos);
        http_resp_pos += *out_actual_length;
        return EBISU_SOCK_OK;
    };
    http_ctx.on_close = [](void*) { return EBISU_SOCK_OK; };
    kii_set_http(&kii, http_ctx.http());

    ExitCtx ctx;
    kii_set_cb_task_continue(&kii, exit_test_continue, &ctx);
    kii_set_cb_task_exit(&kii, exit_test_exit, &ctx);

    // The broker accepts the connection and the subscription, then sends
    // nothing more: each receive after that times out.
    int connects = 0;
    bool connect_ok = true;
    mqtt_ctx.on_connect = [&connects, &connect_ok](void*, const char*, unsigned int) {
        ++connects;
        return connect_ok ? EBISU_SOCK_OK : EBISU_SOCK_FAIL;
    };
    // Everything sent on the MQTT socket, and what had been at each close.
    std::string sent;
    std::vector<std::string> sent_at_closes;
    mqtt_ctx.on_send = [&sent](void*, const char* buffer, size_t length, size_t* out_sent_length) {
        sent.append(buffer, length);
        *out_sent_length = length;
        return EBISU_SOCK_OK;
    };
    mqtt_ctx.on_close = [&ctx, &sent, &sent_at_closes](void*) {
        ++ctx.closes;
        sent_at_closes.push_back(sent);
        return EBISU_SOCK_OK;
    };
    const std::string connack_suback("\x20\x02\x00\x00" "\x90\x03\x00\x01\x00", 9);
    size_t served = 0;
    serve_stream(mqtt_ctx, connack_suback, served);

    SECTION("discontinued while connected") {
        int timeouts = 0;
        ctx.keep_going = [&timeouts](kii_mqtt_task_state_t state) {
            // Ready, and a receive has timed out.
            return !(state == KII_MQTT_ST_RECV_READY && ++timeouts > 1);
        };

        mqtt_start_task(&kii);

        REQUIRE( ctx.exited );
        CHECK( ctx.exit_info.task_state == KII_MQTT_ST_DISCONTINUED );
        CHECK( ctx.exit_info.error == KII_MQTT_ERR_OK );
        CHECK( connects == 1 );
        CHECK( ctx.closes_at_exit == 1 );
        CHECK( ctx.closes == 1 );
        // DISCONNECT, after SUBSCRIBE, before the close, and once.
        REQUIRE( sent_at_closes.size() == 1 );
        CHECK( ends_with_disconnect(sent_at_closes[0]) );
        CHECK( sent == sent_at_closes[0] );
        CHECK( sent.find(std::string("\xe0\x00", 2)) == sent.size() - 2 );
    }

    SECTION("discontinued before connecting") {
        ctx.keep_going = [](kii_mqtt_task_state_t state) {
            return state != KII_MQTT_ST_SOCK_CONNECT;
        };

        mqtt_start_task(&kii);

        REQUIRE( ctx.exited );
        CHECK( ctx.exit_info.task_state == KII_MQTT_ST_DISCONTINUED );
        CHECK( connects == 0 );
        CHECK( ctx.closes == 0 );
        CHECK( sent.empty() );
    }

    // The connection is closed to reconnect, and connecting again fails: it
    // is not closed a second time.
    SECTION("discontinued while connecting again after closing") {
        served = 0;
        serve_stream(mqtt_ctx, "", served); // no CONNACK
        ctx.keep_going = [&connects, &connect_ok](kii_mqtt_task_state_t state) {
            connect_ok = connects == 0;
            return connects < 2;
        };

        mqtt_start_task(&kii);

        REQUIRE( ctx.exited );
        CHECK( ctx.exit_info.task_state == KII_MQTT_ST_DISCONTINUED );
        CHECK( connects == 2 );
        CHECK( ctx.closes == 1 );
        // The broker never accepted CONNECT.
        CHECK_FALSE( ends_with_disconnect(sent) );
    }

    // The broker ends a connection it accepted, and the task reconnects. The
    // stream has ended, so no CONNACK comes for the second CONNECT, and the
    // task is discontinued then: neither close follows a DISCONNECT, the
    // first as that connection is gone, the second as the broker hasn't
    // accepted this one. The client's connect closes that one itself.
    SECTION("closing a connection the broker ended, or hasn't accepted") {
        mqtt_ctx.on_recv = [&connack_suback, &served](void*, char* buffer, size_t length_to_read, size_t* out_actual_length) {
            // Then the end of the stream.
            *out_actual_length = connack_suback.copy(buffer, length_to_read, served);
            served += *out_actual_length;
            return EBISU_SOCK_OK;
        };
        ctx.keep_going = [&connects](kii_mqtt_task_state_t state) {
            return !(connects == 2 && state == KII_MQTT_ST_RECONNECT);
        };

        mqtt_start_task(&kii);

        REQUIRE( ctx.exited );
        CHECK( ctx.exit_info.task_state == KII_MQTT_ST_DISCONTINUED );
        CHECK( connects == 2 );
        REQUIRE( sent_at_closes.size() == 2 );
        CHECK_FALSE( ends_with_disconnect(sent_at_closes[0]) );
        // CONNECT, whose remaining length takes a byte, sent again.
        REQUIRE( sent.size() > 2 );
        const std::string connect = sent.substr(0, 2 + (unsigned char)sent[1]);
        CHECK( connect[0] == 0x10 );
        CHECK( sent_at_closes[1] == sent_at_closes[0] + connect );
        CHECK( sent == sent_at_closes[1] );
    }

    // CONNECT's buffer is checked before the socket connects, so the error
    // that ends the task on a connection is SUBSCRIBE's: a topic too long for
    // the buffer, with a client identifier short enough for CONNECT.
    SECTION("exiting on an error while connected") {
        const std::string topic(40, 't');
        http_responses[1] = http_response("200 OK",
                "{\"installationID\":\"ins.1\",\"username\":\"user\",\"password\":\"pass\","
                "\"mqttTopic\":\"" + topic + "\",\"host\":\"broker\",\"portTCP\":1883,"
                "\"portSSL\":8883,\"X-MQTT-TTL\":2147483647}");
        REQUIRE( kii_set_mqtt_client_id(&kii, "c") == KII_ERR_OK );
        // CONNECT takes 21 bytes, the protocol name, the client identifier,
        // the username and the password; SUBSCRIBE 13 bytes and the topic.
        const size_t size = 40;
        REQUIRE( 21 + 4 + 1 + 4 + 4 <= size );
        REQUIRE( 13 + topic.size() > size );
        mqtt_ctx.set_buff(mqtt_buff, size);
        ctx.keep_going = [](kii_mqtt_task_state_t) { return true; };

        mqtt_start_task(&kii);

        REQUIRE( ctx.exited );
        CHECK( ctx.exit_info.task_state == KII_MQTT_ST_ERR_EXIT );
        CHECK( ctx.exit_info.error == KII_MQTT_ERR_INSUFFICIENT_BUFF );
        CHECK( connects == 1 );
        CHECK( ctx.closes_at_exit == 1 );
        // CONNECT, and DISCONNECT on the connection the broker accepted.
        REQUIRE( sent.size() > 2 );
        CHECK( sent[0] == 0x10 );
        CHECK( sent.size() == (size_t)(2 + (unsigned char)sent[1] + 2) );
        CHECK( ends_with_disconnect(sent) );
    }

    // A buffer too small for CONNECT is found before connecting.
    SECTION("exiting on an error before connecting") {
        mqtt_ctx.set_buff(mqtt_buff, 16);
        ctx.keep_going = [](kii_mqtt_task_state_t) { return true; };

        mqtt_start_task(&kii);

        REQUIRE( ctx.exited );
        CHECK( ctx.exit_info.task_state == KII_MQTT_ST_ERR_EXIT );
        CHECK( ctx.exit_info.error == KII_MQTT_ERR_INSUFFICIENT_BUFF );
        CHECK( connects == 0 );
        CHECK( ctx.closes == 0 );
        CHECK( sent.empty() );
    }
}

// Onboarding installs push and returns the MQTT endpoint, so the push task need
// not install push and fetch the endpoint from Kii Cloud as well.
TEST_CASE( "The push task connects with the endpoint onboarding returned" ) {
    char kii_buff[2048];
    char mqtt_buff[1024];

    kii_t kii;
    kii_init(&kii);
    khct::cb::MqttCtx mqtt_ctx;
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    kii_set_site(&kii, "api.kii.com");
    kii_set_app_id(&kii, "dummyAppID");
    kii_set_buff(&kii, kii_buff, sizeof(kii_buff));
    mqtt_ctx.set_buff(mqtt_buff, sizeof(mqtt_buff));
    kii_set_system(&kii, khct::cb::delay_only_system());
    mqtt_ctx.set_system(khct::cb::delay_only_system());
    khct::HttpScript http;
    http.attach(&kii);

    const std::string endpoint =
        "{\"installationID\":\"ins.1\",\"username\":\"user.1\",\"password\":\"pass.1\","
        "\"mqttTopic\":\"topic.1\",\"host\":\"mqtt.example.com\",\"portTCP\":1883,"
        "\"portSSL\":8883,\"portWS\":12470,\"portWSS\":12473,\"ttl\":2147483647}";
    // Onboarding: a single request, authorized with the app's ID.
    auto onboard = [&](const std::string& onboarding_body) {
        http.responses.push_back(khct::http_response(200, onboarding_body));
        return kii_ti_onboard(&kii, "vendor.1", "password", NULL, NULL, NULL, NULL);
    };

    SECTION("it connects with it, to the host and port it gave") {
        REQUIRE( onboard("{\"accessToken\":\"tok\",\"thingID\":\"th.1\",\"mqttEndpoint\":" +
                    endpoint + "}") == KII_ERR_OK );
        CHECK( std::string(kii._author.access_token) == "tok" );

        mqtt_state_t state;
        _init_mqtt_state(&kii, &state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_SOCK_CONNECT );
        CHECK( std::string(state.ins_id.id) == "ins.1" );
        CHECK( std::string(state.endpoint.username) == "user.1" );
        CHECK( std::string(state.endpoint.password) == "pass.1" );
        CHECK( std::string(state.endpoint.topic) == "topic.1" );
        CHECK( state.endpoint.port_tcp == 1883 );

        std::string host;
        uint16_t port = 0;
        mqtt_ctx.on_connect = [&host, &port](void*, const char* h, uint16_t p) {
            host = h;
            port = p;
            return EBISU_SOCK_OK;
        };
        // CONNECT, and CONNACK accepting it, in the same step.
        socket_defaults(mqtt_ctx);
        serve_bytes(mqtt_ctx, connack_accepted);
        _mqtt_state_sock_connect(&state);
        CHECK( state.info.task_state == KII_MQTT_ST_RECV_SUBACK );
        CHECK( host == "mqtt.example.com" );
        CHECK( port == 8883 );
        // Only the onboarding went to the server.
        CHECK( http.requests.size() == 1 );
    }

    SECTION("credentials the broker refuses are fetched again for the installation onboarding made") {
        REQUIRE( onboard("{\"accessToken\":\"tok\",\"thingID\":\"th.1\",\"mqttEndpoint\":" +
                    endpoint + "}") == KII_ERR_OK );
        mqtt_state_t state;
        _init_mqtt_state(&kii, &state);
        // Where a refused CONNACK sends the task.
        state.info.task_state = KII_MQTT_ST_GET_ENDPOINT;
        http.responses.push_back(mqtt_endpoint_response("1883", "8883", "2147483647"));
        _mqtt_state_get_endpoint(&state);
        CHECK( state.info.task_state == KII_MQTT_ST_SOCK_CONNECT );
        REQUIRE( http.requests.size() == 2 );
        CHECK( khct::contains(http.requests[1],
                    "GET /api/apps/dummyAppID/installations/ins.1/mqtt-endpoint ") );
    }

    SECTION("without an endpoint it installs push and fetches one") {
        const struct {
            const char* what;
            std::string body;
        } cases[] = {
            { "MQTT not enabled", "{\"accessToken\":\"tok\",\"thingID\":\"th.1\"}" },
            { "an endpoint lacking its SSL port",
                "{\"accessToken\":\"tok\",\"thingID\":\"th.1\",\"mqttEndpoint\":{\"installationID\":\"ins.1\","
                "\"username\":\"user.1\",\"password\":\"pass.1\",\"mqttTopic\":\"topic.1\","
                "\"host\":\"mqtt.example.com\",\"portTCP\":1883}}" },
            { "an endpoint with a port out of range",
                "{\"accessToken\":\"tok\",\"thingID\":\"th.1\",\"mqttEndpoint\":{\"installationID\":\"ins.1\","
                "\"username\":\"user.1\",\"password\":\"pass.1\",\"mqttTopic\":\"topic.1\","
                "\"host\":\"mqtt.example.com\",\"portTCP\":1883,\"portSSL\":65536}}" },
        };
        for (const auto& c : cases) {
            INFO( c.what );
            // An earlier onboarding's endpoint does not outlive the next one.
            REQUIRE( onboard("{\"accessToken\":\"tok\",\"thingID\":\"th.1\",\"mqttEndpoint\":" +
                        endpoint + "}") == KII_ERR_OK );
            REQUIRE( onboard(c.body) == KII_ERR_OK );
            CHECK( std::string(kii._author.access_token) == "tok" );
            mqtt_state_t state;
            _init_mqtt_state(&kii, &state);
            CHECK( state.info.task_state == KII_MQTT_ST_INSTALL_PUSH );
        }
    }

    SECTION("acting as another thing, it installs push and fetches an endpoint") {
        REQUIRE( onboard("{\"accessToken\":\"tok\",\"thingID\":\"th.1\",\"mqttEndpoint\":" +
                    endpoint + "}") == KII_ERR_OK );
        strcpy(kii._author.author_id, "th.2");
        mqtt_state_t state;
        _init_mqtt_state(&kii, &state);
        CHECK( state.info.task_state == KII_MQTT_ST_INSTALL_PUSH );
    }

    SECTION("an onboarding response without a token is still refused") {
        CHECK( onboard("{\"thingID\":\"th.1\",\"mqttEndpoint\":" + endpoint + "}") ==
                KII_ERR_PARSE_JSON );
    }
}

namespace {

// Stops the task after the given number of calls, and adds up its waits.
struct RetryCtx {
    int continues_left;
    uint32_t waited_ms;
    uint32_t longest_wait_ms;
    int connects;
};

bool retry_continue(void* task_info, void* userdata) {
    return ((RetryCtx*)userdata)->continues_left-- > 0;
}

void retry_delay(uint32_t ms, void* userdata) {
    RetryCtx* ctx = (RetryCtx*)userdata;
    ctx->waited_ms += ms;
    if (ms > ctx->longest_wait_ms) {
        ctx->longest_wait_ms = ms;
    }
}

ebisu_sock_code_t retry_connect_fail(void* context, const char* host, uint16_t port) {
    ++((RetryCtx*)context)->connects;
    return EBISU_SOCK_FAIL;
}

}

// A request that times out never had an answer, like one that fails on the
// network, so the push task tries it again rather than ending.
TEST_CASE( "A request of the push task that times out is tried again" ) {
    char buff[1024];
    kii_t kii;
    kii_init(&kii);
    kii_set_site(&kii, "api.kii.com");
    kii_set_app_id(&kii, "dummyAppID");
    kii_set_buff(&kii, buff, sizeof(buff));
    strcpy(kii._author.author_id, "th.1");
    strcpy(kii._author.access_token, "tok");
    uint64_t now = 1000;
    khct::cb::SystemCtx sys;
    sys.on_delay_ms = [&now](uint32_t ms) { now += ms; };
    sys.on_monotonic_ms = [&now]() { return now; };
    kii_set_system(&kii, sys.system());
    REQUIRE( kii_set_request_timeout(&kii, 1) == KII_ERR_OK );

    // Kii Cloud answers a byte every 100 ms, timed by khc's system.
    khct::HttpScript script;
    script.attach(&kii);
    khc_set_system(&script.khc, sys.system());
    script.responses = { khct::http_response(201, "{\"installationID\":\"ins.1\"}") };
    auto recv = script.ctx.on_recv;
    script.ctx.on_recv = [&now, recv](void* ctx, char* buffer, size_t, size_t* out_actual_length) {
        now += 100;
        return recv(ctx, buffer, 1, out_actual_length);
    };

    mqtt_state_t state;
    _init_mqtt_state(&kii, &state);
    REQUIRE( state.info.task_state == KII_MQTT_ST_INSTALL_PUSH );
    _mqtt_state_install_push(&state);
    CHECK( state.info.task_state == KII_MQTT_ST_INSTALL_PUSH );
    CHECK( state.info.error == KII_MQTT_ERR_OK );
    CHECK( state.wait_left_ms > 0 );
}

// Another task may call an API on the kii_t while the push task runs: the
// task's own requests are made under the lock the two share.
TEST_CASE( "The push task holds the HTTP lock for each request of its own, and not for a wait" ) {
    char buff[1024];
    kii_t kii;
    kii_init(&kii);
    kii_set_site(&kii, "api.kii.com");
    kii_set_app_id(&kii, "dummyAppID");
    kii_set_buff(&kii, buff, sizeof(buff));
    strcpy(kii._author.author_id, "th.1");
    strcpy(kii._author.access_token, "tok");
    int depth = 0;
    int taken = 0;
    khct::cb::LockCtx lock;
    lock.on_lock = [&]() { ++depth; ++taken; };
    lock.on_unlock = [&]() { --depth; };
    std::vector<int> depth_at_delay;
    khct::cb::SystemCtx sys;
    sys.on_delay_ms = [&](uint32_t) { depth_at_delay.push_back(depth); };
    kii_set_system(&kii, sys.system());
    khct::HttpScript script;
    script.attach(&kii);
    std::vector<int> depth_at_connect;
    script.on_connect = [&](size_t) { depth_at_connect.push_back(depth); };
    std::vector<int> depth_at_event;
    struct Events { std::vector<int>* depths; int* depth; } events = { &depth_at_event, &depth };
    kii_set_cb_mqtt_event(&kii, [](kii_mqtt_event_t, uint32_t, void* userdata) {
        Events* e = (Events*)userdata;
        e->depths->push_back(*e->depth);
    }, &events);

    mqtt_state_t state;
    _init_mqtt_state(&kii, &state);
    REQUIRE( state.info.task_state == KII_MQTT_ST_INSTALL_PUSH );
    const std::string installed = khct::http_response(201, "{\"installationID\":\"ins.1\"}");
    const std::string endpoint = khct::http_response(200,
            "{\"installationID\":\"ins.1\",\"username\":\"u\",\"password\":\"p\",\"mqttTopic\":\"t\","
            "\"host\":\"broker.example.com\",\"portTCP\":1883,\"portSSL\":8883,\"X-MQTT-TTL\":1}");

    SECTION("with the lock set") {
        kii_set_http_lock(&kii, lock.get());
        script.responses = { installed, endpoint };
        _mqtt_state_install_push(&state);
        CHECK( state.info.task_state == KII_MQTT_ST_GET_ENDPOINT );
        CHECK( depth == 0 );
        CHECK( taken == 1 );
        _mqtt_state_get_endpoint(&state);
        CHECK( state.info.task_state == KII_MQTT_ST_SOCK_CONNECT );
        CHECK( depth == 0 );
        CHECK( taken == 2 );
        CHECK( depth_at_connect == std::vector<int>({ 1, 1 }) );
        // The wait before the endpoint is asked for.
        CHECK( depth_at_delay == std::vector<int>({ 0 }) );
    }

    SECTION("released when the request fails, its status read under it") {
        kii_set_http_lock(&kii, lock.get());
        script.responses = { khct::http_response(503, "{}"), khct::http_response(404, "{}") };
        _mqtt_state_install_push(&state);
        CHECK( depth == 0 );
        // As after an installation, which this one wasn't.
        strcpy(state.ins_id.id, "ins.1");
        state.info.task_state = KII_MQTT_ST_GET_ENDPOINT;
        _mqtt_state_get_endpoint(&state);
        CHECK( depth == 0 );
        CHECK( taken == 2 );
        CHECK( depth_at_connect == std::vector<int>({ 1, 1 }) );
        CHECK( depth_at_event == std::vector<int>({ 1, 1 }) );
    }

    SECTION("without one, as before") {
        script.responses = { installed, endpoint };
        _mqtt_state_install_push(&state);
        _mqtt_state_get_endpoint(&state);
        CHECK( state.info.task_state == KII_MQTT_ST_SOCK_CONNECT );
        CHECK( taken == 0 );
    }
}

TEST_CASE( "The waits between attempts" ) {
    kii_t kii;
    kii_init(&kii);
    khct::cb::MqttCtx mqtt_ctx;
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    strcpy(kii._author.author_id, "th.1");
    // The client checks SUBSCRIBE fits.
    char mqtt_buff[256];
    mqtt_ctx.set_buff(mqtt_buff, sizeof(mqtt_buff));
    mqtt_ctx.on_close = [](void* socket_ctx) { return EBISU_SOCK_OK; };

    mqtt_state_t state;
    _init_mqtt_state(&kii, &state);

    // What the broker sends, and then no packet.
    std::string to_recv;
    mqtt_ctx.on_recv = [&to_recv](void*, char* buffer, size_t length_to_read, size_t* out_actual_length) {
        if (to_recv.empty()) {
            return EBISU_SOCK_AGAIN;
        }
        *out_actual_length = to_recv.copy(buffer, length_to_read);
        to_recv.erase(0, *out_actual_length);
        return EBISU_SOCK_OK;
    };
    // A SUBACK that grants the subscription, on a connection the broker
    // accepted.
    auto subscribe = [&]() {
        to_recv = std::string("\x90\x03\x00\x01\x00", 5);
        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_SUBACK);
        _mqtt_state_recv_suback(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECV_READY );
    };

    SECTION("double from about a second to at most five minutes") {
        uint32_t base_ms = 2000;
        for (int attempt = 0; attempt < 12; ++attempt) {
            INFO("attempt " << attempt);
            _mqtt_state_reconnect(&state);
            CHECK( state.wait_left_ms >= base_ms / 2 );
            CHECK( state.wait_left_ms <= base_ms );
            base_ms = base_ms * 2 > 300000 ? 300000 : base_ms * 2;
        }
    }

    SECTION("the same waits as the task's own before ebisu_retry.h") {
        uint32_t base_ms = 2000;
        for (int attempt = 0; attempt < 12; ++attempt) {
            INFO("attempt " << attempt);
            // FNV-1a of the thing's ID, mixed with the wait.
            uint32_t hash = 2166136261U;
            for (const char* c = "th.1"; *c != '\0'; ++c) {
                hash = (hash ^ (unsigned char)*c) * 16777619U;
            }
            hash = (hash ^ base_ms) * 16777619U;
            _mqtt_state_reconnect(&state);
            CHECK( state.wait_left_ms == base_ms / 2 + hash % (base_ms / 2 + 1) );
            base_ms = base_ms * 2 > 300000 ? 300000 : base_ms * 2;
        }
    }

    SECTION("double up to the longest wait set") {
        REQUIRE( kii_set_mqtt_retry_wait_max(&kii, 30) == KII_ERR_OK );
        uint32_t base_ms = 2000;
        for (int attempt = 0; attempt < 8; ++attempt) {
            INFO("attempt " << attempt);
            _mqtt_state_reconnect(&state);
            CHECK( state.wait_left_ms >= base_ms / 2 );
            CHECK( state.wait_left_ms <= base_ms );
            base_ms = base_ms * 2 > 30000 ? 30000 : base_ms * 2;
        }
        CHECK( state.retry_wait_ms == 30000 );
    }

    SECTION("double past five minutes to a longer longest wait") {
        REQUIRE( kii_set_mqtt_retry_wait_max(&kii, 3600) == KII_ERR_OK );
        uint32_t base_ms = 2000;
        uint32_t longest_ms = 0;
        for (int attempt = 0; attempt < 14; ++attempt) {
            INFO("attempt " << attempt);
            _mqtt_state_reconnect(&state);
            CHECK( state.wait_left_ms >= base_ms / 2 );
            CHECK( state.wait_left_ms <= base_ms );
            longest_ms = state.wait_left_ms > longest_ms ? state.wait_left_ms : longest_ms;
            base_ms = base_ms * 2 > 3600000 ? 3600000 : base_ms * 2;
        }
        CHECK( longest_ms >= 1800000 );
        CHECK( state.retry_wait_ms == 3600000 );
    }

    SECTION("a longest wait shorter than the first cuts that short too") {
        REQUIRE( kii_set_mqtt_retry_wait_max(&kii, 1) == KII_ERR_OK );
        for (int attempt = 0; attempt < 4; ++attempt) {
            INFO("attempt " << attempt);
            _mqtt_state_reconnect(&state);
            CHECK( state.wait_left_ms >= 500 );
            CHECK( state.wait_left_ms <= 1000 );
        }
    }

    SECTION("the longest wait the setter takes") {
        CHECK( kii_set_mqtt_retry_wait_max(&kii, 4294967) == KII_ERR_OK );
        CHECK( kii._mqtt_retry_wait_max_ms == 4294967000U );
        state.retry_wait_ms = 4294967000U;
        _mqtt_state_reconnect(&state);
        CHECK( state.wait_left_ms >= 4294967000U / 2 );
        CHECK( state.retry_wait_ms == 4294967000U );
    }

    SECTION("a longest wait out of range changes nothing") {
        REQUIRE( kii_set_mqtt_retry_wait_max(&kii, 30) == KII_ERR_OK );
        CHECK( kii_set_mqtt_retry_wait_max(&kii, 0) == KII_ERR_FAIL );
        CHECK( kii_set_mqtt_retry_wait_max(&kii, 4294968) == KII_ERR_FAIL );
        CHECK( kii._mqtt_retry_wait_max_ms == 30000 );
    }

    SECTION("differ from one thing to another") {
        std::set<uint32_t> waits;
        for (int thing = 0; thing < 64; ++thing) {
            strcpy(kii._author.author_id, ("th." + std::to_string(thing)).c_str());
            _init_mqtt_state(&kii, &state);
            state.retry_wait_ms = 300000;
            _mqtt_state_reconnect(&state);
            waits.insert(state.wait_left_ms);
        }
        CHECK( waits.size() > 32 );
    }

    // With an endpoint of the application's there may be no thing: the waits
    // still differ from one device to another.
    SECTION("differ from one device to another with no thing, by the client identifier, or username and topic") {
        kii._author.author_id[0] = '\0';
        kii_mqtt_endpoint_t given;
        memset(&given, 0, sizeof(given));
        strcpy(given.host, "broker.example.com");
        std::vector<std::string> ids;
        for (int device = 0; device < 64; ++device) {
            ids.push_back("dev." + std::to_string(device));
        }
        auto wait_of = [&]() {
            kii._mqtt_endpoint = given;
            kii._mqtt_endpoint_given = true;
            _init_mqtt_state(&kii, &state);
            state.retry_wait_ms = 300000;
            _mqtt_state_reconnect(&state);
            return state.wait_left_ms;
        };

        std::set<uint32_t> by_topic, by_username, by_client_id;
        for (const std::string& id : ids) {
            strcpy(given.topic, id.c_str());
            by_topic.insert(wait_of());
        }
        CHECK( by_topic.size() > 32 );

        strcpy(given.topic, "one-topic");
        for (const std::string& id : ids) {
            strcpy(given.username, id.c_str());
            by_username.insert(wait_of());
        }
        CHECK( by_username.size() > 32 );

        // A fleet on one account of the broker's: the topics tell its devices apart.
        std::set<uint32_t> shared_account;
        strcpy(given.username, "one-user");
        for (const std::string& id : ids) {
            strcpy(given.topic, id.c_str());
            shared_account.insert(wait_of());
        }
        CHECK( shared_account.size() > 32 );

        // The same text for both, as a broker may hand out, doesn't cancel out.
        std::set<uint32_t> same_text;
        for (const std::string& id : ids) {
            strcpy(given.topic, id.c_str());
            strcpy(given.username, id.c_str());
            same_text.insert(wait_of());
        }
        CHECK( same_text.size() > 32 );

        strcpy(given.topic, "one-topic");
        strcpy(given.username, "one-user");
        for (const std::string& id : ids) {
            REQUIRE( kii_set_mqtt_client_id(&kii, id.c_str()) == KII_ERR_OK );
            by_client_id.insert(wait_of());
        }
        CHECK( by_client_id.size() > 32 );

        // The thing's ID, where there is one, as before: whatever the rest.
        strcpy(kii._author.author_id, "th.1");
        std::set<uint32_t> by_thing;
        for (const std::string& id : ids) {
            REQUIRE( kii_set_mqtt_client_id(&kii, id.c_str()) == KII_ERR_OK );
            strcpy(given.username, id.c_str());
            by_thing.insert(wait_of());
        }
        CHECK( by_thing.size() == 1 );
        kii_set_mqtt_client_id(&kii, NULL);
        kii._mqtt_endpoint_given = false;
    }

    SECTION("do not differ between runs of one thing") {
        _mqtt_state_reconnect(&state);
        uint32_t wait_ms = state.wait_left_ms;
        _init_mqtt_state(&kii, &state);
        _mqtt_state_reconnect(&state);
        CHECK( state.wait_left_ms == wait_ms );
    }

    // A broker that closes connections as soon as they are made, as one does
    // when another client connects with the same client ID, isn't reconnected
    // to every few seconds.
    SECTION("start again once a connection has stayed subscribed for 30 seconds") {
        uint64_t now_ms = 1000;
        khct::cb::SystemCtx sys;
        sys.on_monotonic_ms = [&now_ms]() { return now_ms; };
        kii_set_system(&kii, sys.system());
        mqtt_ctx.set_system(sys.system());
        _mqtt_state_reconnect(&state);
        _mqtt_state_reconnect(&state);
        REQUIRE( state.retry_wait_ms == 8000 );

        // Lost sooner, the waits go on doubling.
        subscribe();
        now_ms += 29999;
        _mqtt_state_reconnect(&state);
        CHECK( state.retry_wait_ms == 16000 );
        CHECK( state.wait_left_ms >= 4000 );
        CHECK( state.wait_left_ms <= 8000 );

        subscribe();
        now_ms += 30000;
        _mqtt_state_reconnect(&state);
        CHECK( state.retry_wait_ms == 4000 );
        CHECK( state.wait_left_ms >= 1000 );
        CHECK( state.wait_left_ms <= 2000 );

        // However long it takes, a connection that isn't subscribed doesn't
        // start them again.
        now_ms += 3600000;
        _mqtt_state_reconnect(&state);
        CHECK( state.retry_wait_ms == 8000 );
    }

    SECTION("without a monotonic clock, by the task's receive timeouts and waits") {
        khct::cb::SystemCtx sys;
        sys.ops.monotonic_ms = NULL;
        kii_set_system(&kii, sys.system());
        mqtt_ctx.set_system(sys.system());
        kii._keep_alive_interval = 0;
        // Each wait counts for what kmqtt says it waited: the receive
        // timeout, 5 seconds, and the second it waits after a receive that
        // timed out, as the socket has no recv_wait.
        mqtt_ctx.set_to_recv(5);
        auto stay_subscribed = [&](int receives) {
            subscribe();
            for (int i = 0; i < receives; ++i) {
                _mqtt_state_recv_ready(&state);
                REQUIRE( state.info.task_state == KII_MQTT_ST_RECV_READY );
            }
        };
        _mqtt_state_reconnect(&state);
        _mqtt_state_reconnect(&state);
        REQUIRE( state.retry_wait_ms == 8000 );

        // 30 seconds.
        stay_subscribed(5);
        _mqtt_state_reconnect(&state);
        CHECK( state.retry_wait_ms == 4000 );

        // 24, the time of the connection before not counted.
        stay_subscribed(4);
        _mqtt_state_reconnect(&state);
        CHECK( state.retry_wait_ms == 8000 );
    }
}

namespace {

struct CredentialsCtx {
    int calls = 0;
    bool give = true;
    bool unterminated = false;
};

bool give_credentials(kii_mqtt_endpoint_t* endpoint, void* userdata)
{
    CredentialsCtx* ctx = (CredentialsCtx*)userdata;
    ++ctx->calls;
    if (ctx->unterminated) {
        memset(endpoint->password, 'p', sizeof(endpoint->password));
    } else {
        strcpy(endpoint->password, "newPassword");
    }
    return ctx->give;
}

}

// The task could only start with push's own flow: an application that had a
// broker's credentials some other way had to write the task's private fields.
TEST_CASE( "The MQTT task with an endpoint of the application's" ) {
    char mqtt_buff[1024];
    kii_t kii;
    kii_init(&kii);
    khct::cb::MqttCtx mqtt_ctx;
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    mqtt_ctx.set_buff(mqtt_buff, sizeof(mqtt_buff));
    kii_set_cb_mqtt_message(&kii, khct::cb::cb_push, NULL);
    mqtt_ctx.set_to_recv(15);
    strcpy(kii._author.author_id, "th.1");
    int tasks = 0;
    khct::cb::SystemCtx sys;
    sys.on_task_create = [&tasks](const char*, EBISU_TASK_ENTRY, void*) {
        ++tasks;
        return EBISU_TASK_OK;
    };
    kii_set_system(&kii, sys.system());
    mqtt_ctx.set_system(sys.system());
    std::string sent;
    bool connect_ok = true;
    mqtt_ctx.on_connect = [&connect_ok](void*, const char*, uint16_t) {
        return connect_ok ? EBISU_SOCK_OK : EBISU_SOCK_FAIL;
    };
    mqtt_ctx.on_send = [&sent](void*, const char* buffer, size_t length, size_t* out_sent_length) {
        sent.append(buffer, length);
        *out_sent_length = length;
        return EBISU_SOCK_OK;
    };
    mqtt_ctx.on_close = [](void*) { return EBISU_SOCK_OK; };
    size_t served = 0;

    kii_mqtt_endpoint_t endpoint;
    memset(&endpoint, 0, sizeof(endpoint));
    strcpy(endpoint.host, "broker.example.com");
    strcpy(endpoint.topic, "devices/1");
    strcpy(endpoint.username, "user");
    strcpy(endpoint.password, "pass");
    endpoint.port_ssl = 8883;

    SECTION("starts with neither the HTTP socket nor the buffer, with a copy") {
        REQUIRE( kii_start_mqtt_task_with_endpoint(&kii, &endpoint, 60) == KII_ERR_OK );
        CHECK( tasks == 1 );
        strcpy(endpoint.host, "changed");
        CHECK( strcmp(kii._mqtt_endpoint.host, "broker.example.com") == 0 );
        CHECK( kii._keep_alive_interval == 60 );
    }

    SECTION("refuses an endpoint that isn't one, starting nothing") {
        kii_mqtt_endpoint_t bad = endpoint;
        memset(bad.username, 'u', sizeof(bad.username));
        CHECK( kii_start_mqtt_task_with_endpoint(&kii, &bad, 60) == KII_ERR_TOO_LARGE_DATA );
        bad = endpoint;
        memset(bad.host, 'h', sizeof(bad.host));
        CHECK( kii_start_mqtt_task_with_endpoint(&kii, &bad, 60) == KII_ERR_TOO_LARGE_DATA );
        bad = endpoint;
        bad.host[0] = '\0';
        CHECK( kii_start_mqtt_task_with_endpoint(&kii, &bad, 60) == KII_ERR_FAIL );
        bad = endpoint;
        bad.topic[0] = '\0';
        CHECK( kii_start_mqtt_task_with_endpoint(&kii, &bad, 60) == KII_ERR_FAIL );
        CHECK( kii_start_mqtt_task_with_endpoint(&kii, NULL, 60) == KII_ERR_FAIL );
        CHECK( kii_start_mqtt_task_with_endpoint(&kii, &endpoint, 65536) == KII_ERR_FAIL );
        kii_set_cb_mqtt_message(&kii, NULL, NULL);
        CHECK( kii_start_mqtt_task_with_endpoint(&kii, &endpoint, 60) == KII_ERR_FAIL );
        CHECK( tasks == 0 );
    }

    SECTION("connects with it, whatever onboarding returned") {
        strcpy(kii._onboarded_thing_id, "th.1");
        strcpy(kii._mqtt_endpoint.host, "kii-broker");
        REQUIRE( kii_start_mqtt_task_with_endpoint(&kii, &endpoint, 60) == KII_ERR_OK );
        mqtt_state_t state;
        _init_mqtt_state(&kii, &state);
        CHECK( state.info.task_state == KII_MQTT_ST_SOCK_CONNECT );
        CHECK( strcmp(state.endpoint.host, "broker.example.com") == 0 );

        // kii keeps one endpoint, which the application's replaced, so a push
        // task started after it uses push's own flow from the start: it
        // installs push and fetches the endpoint, rather than connecting with
        // the application's taken for onboarding's.
        CHECK( kii._onboarded_thing_id[0] == '\0' );
        kii._push_task_running = false;
        char buff[256];
        kii_set_buff(&kii, buff, sizeof(buff));
        khct::cb::HttpCtx http_ctx;
        kii_set_http(&kii, http_ctx.http());
        REQUIRE( kii_start_push_task(&kii, 60) == KII_ERR_OK );
        _init_mqtt_state(&kii, &state);
        CHECK( state.info.task_state == KII_MQTT_ST_INSTALL_PUSH );
        CHECK( state.endpoint.host[0] == '\0' );
    }

    SECTION("with the client identifier set, or the topic") {
        REQUIRE( kii_start_mqtt_task_with_endpoint(&kii, &endpoint, 60) == KII_ERR_OK );
        mqtt_state_t state;
        _init_mqtt_state(&kii, &state);
        // Each time on a new connection, as RECONNECT leaves the last one.
        auto connect = [&state, &sent, &mqtt_ctx]() {
            _mqtt_state_reconnect(&state);
            sent.clear();
            connect_accepted(&state, mqtt_ctx);
        };
        connect();
        CHECK( sent.find(std::string("\x00\x09" "devices/1" "\x00\x04" "user", 17)) != std::string::npos );

        REQUIRE( kii_set_mqtt_client_id(&kii, "client-7") == KII_ERR_OK );
        connect();
        CHECK( sent.find(std::string("\x00\x08" "client-7" "\x00\x04" "user", 16)) != std::string::npos );
        CHECK( sent.find("devices/1") == std::string::npos );

        const std::string long_id(65536, 'c');
        CHECK( kii_set_mqtt_client_id(&kii, long_id.c_str()) == KII_ERR_TOO_LARGE_DATA );
        CHECK( kii_set_mqtt_client_id(&kii, NULL) == KII_ERR_OK );
        connect();
        CHECK( sent.find("devices/1") != std::string::npos );
    }

    SECTION("asks for new credentials when the broker refuses them") {
        CredentialsCtx creds;
        kii_set_cb_mqtt_credentials(&kii, give_credentials, &creds);
        REQUIRE( kii_start_mqtt_task_with_endpoint(&kii, &endpoint, 60) == KII_ERR_OK );
        mqtt_state_t state;
        _init_mqtt_state(&kii, &state);
        const std::string refused("\x20\x02\x00\x05", 4);

        SECTION("and connects with them") {
            serve_stream(mqtt_ctx, refused, served);
            ready_to_connect(&state, mqtt_ctx);
            _mqtt_state_sock_connect(&state);
            CHECK( creds.calls == 1 );
            CHECK( state.info.task_state == KII_MQTT_ST_SOCK_CONNECT );
            CHECK( state.wait_left_ms > 0 );
            CHECK( strcmp(state.endpoint.password, "newPassword") == 0 );
        }

        SECTION("or ends without") {
            creds.give = false;
            serve_stream(mqtt_ctx, refused, served);
            ready_to_connect(&state, mqtt_ctx);
            _mqtt_state_sock_connect(&state);
            CHECK( creds.calls == 1 );
            CHECK( state.info.task_state == KII_MQTT_ST_ERR_EXIT );
            CHECK( state.info.error == KII_MQTT_ERR_CREDENTIALS );
        }

        SECTION("or ends with ones that aren't") {
            creds.unterminated = true;
            serve_stream(mqtt_ctx, refused, served);
            ready_to_connect(&state, mqtt_ctx);
            _mqtt_state_sock_connect(&state);
            CHECK( state.info.task_state == KII_MQTT_ST_ERR_EXIT );
            CHECK( state.info.error == KII_MQTT_ERR_CREDENTIALS );
        }

        SECTION("or ends without a callback") {
            kii_set_cb_mqtt_credentials(&kii, NULL, NULL);
            serve_stream(mqtt_ctx, refused, served);
            ready_to_connect(&state, mqtt_ctx);
            _mqtt_state_sock_connect(&state);
            CHECK( creds.calls == 0 );
            CHECK( state.info.task_state == KII_MQTT_ST_ERR_EXIT );
            CHECK( state.info.error == KII_MQTT_ERR_CREDENTIALS );
        }
    }

    SECTION("isn't asked of a push task, which gets them from Kii Cloud") {
        CredentialsCtx creds;
        kii_set_cb_mqtt_credentials(&kii, give_credentials, &creds);
        mqtt_state_t state;
        _init_mqtt_state(&kii, &state);
        state.endpoint = endpoint;
        serve_stream(mqtt_ctx, std::string("\x20\x02\x00\x05", 4), served);
        ready_to_connect(&state, mqtt_ctx);
        _mqtt_state_sock_connect(&state);
        CHECK( creds.calls == 0 );
        CHECK( state.info.task_state == KII_MQTT_ST_GET_ENDPOINT );
    }

    SECTION("goes on trying a broker it can't reach") {
        connect_ok = false;
        REQUIRE( kii_start_mqtt_task_with_endpoint(&kii, &endpoint, 60) == KII_ERR_OK );
        mqtt_state_t state;
        _init_mqtt_state(&kii, &state);
        for (int attempt = 0; attempt < 10; ++attempt) {
            INFO( "attempt " << attempt );
            _mqtt_state_sock_connect(&state);
            CHECK( state.info.task_state == KII_MQTT_ST_SOCK_CONNECT );
        }
    }
}

TEST_CASE( "A broker that cannot be reached" ) {
    kii_t kii;
    kii_init(&kii);
    khct::cb::MqttCtx mqtt_ctx;
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    strcpy(kii._author.author_id, "th.1");
    // The client checks CONNECT fits before it connects.
    char mqtt_buff[256];
    mqtt_ctx.set_buff(mqtt_buff, sizeof(mqtt_buff));
    RetryCtx ctx = {};
    mqtt_ctx.on_connect = [&ctx](void*, const char* host, uint16_t port) {
        return retry_connect_fail(&ctx, host, port);
    };
    khct::cb::SystemCtx sys;
    sys.on_delay_ms = [&ctx](uint32_t ms) { retry_delay(ms, &ctx); };
    kii_set_system(&kii, sys.system());
    mqtt_ctx.set_system(sys.system());

    mqtt_state_t state;
    _init_mqtt_state(&kii, &state);
    strcpy(state.endpoint.host, "mqtt.example.com");
    state.info.task_state = KII_MQTT_ST_SOCK_CONNECT;

    for (int attempt = 1; attempt < 8; ++attempt) {
        INFO("attempt " << attempt);
        _mqtt_state_sock_connect(&state);
        CHECK( state.info.task_state == KII_MQTT_ST_SOCK_CONNECT );
        CHECK( state.wait_left_ms > 0 );
    }
    _mqtt_state_sock_connect(&state);
    CHECK( state.info.task_state == KII_MQTT_ST_GET_ENDPOINT );
    CHECK( state.info.error == KII_MQTT_ERR_OK );
    CHECK( state.connect_failures == 0 );
}

// A wait of minutes in a single delay would leave the application waiting that
// long for a stopped task.
TEST_CASE( "The task can be stopped during a wait" ) {
    kii_t kii;
    kii_init(&kii);
    khct::cb::MqttCtx mqtt_ctx;
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    kii_set_app_id(&kii, "app");
    strcpy(kii._author.author_id, "th.1");
    strcpy(kii._onboarded_thing_id, "th.1");
    // As onboarding gives it, for the endpoint to be asked for again.
    strcpy(kii._onboarded_installation_id.id, "ins.1");
    strcpy(kii._mqtt_endpoint.host, "mqtt.example.com");

    char kii_buff[512];
    kii_set_buff(&kii, kii_buff, sizeof(kii_buff));
    // The client checks CONNECT fits before it connects.
    char mqtt_buff[256];
    mqtt_ctx.set_buff(mqtt_buff, sizeof(mqtt_buff));

    RetryCtx ctx = {};
    ctx.continues_left = 1000;
    mqtt_ctx.on_connect = [&ctx](void*, const char* host, uint16_t port) {
        return retry_connect_fail(&ctx, host, port);
    };
    khct::cb::SystemCtx sys;
    sys.on_delay_ms = [&ctx](uint32_t ms) { retry_delay(ms, &ctx); };
    kii_set_system(&kii, sys.system());
    mqtt_ctx.set_system(sys.system());
    kii_set_cb_task_continue(&kii, retry_continue, &ctx);

    // The broker is out of reach, and Kii Cloud says to try later.
    khct::cb::HttpCtx http_ctx;
    kii_set_http(&kii, http_ctx.http());
    http_ctx.on_connect = [](void* socket_context, const char* host, uint16_t port) {
        return EBISU_SOCK_OK;
    };
    http_ctx.on_send = [](void* socket_context, const char* buffer, size_t length, size_t* out_sent_length) {
        *out_sent_length = length;
        return EBISU_SOCK_OK;
    };
    const std::string resp = "HTTP/1.1 503 Service Unavailable\r\n\r\n";
    size_t resp_pos = 0;
    http_ctx.on_recv = [&](void* socket_context, char* buffer, size_t length_to_read, size_t* out_actual_length) {
        *out_actual_length = resp.copy(buffer, length_to_read, resp_pos);
        resp_pos += *out_actual_length;
        return EBISU_SOCK_OK;
    };
    http_ctx.on_close = [&resp_pos](void* socket_ctx) {
        resp_pos = 0;
        return EBISU_SOCK_OK;
    };

    mqtt_start_task(&kii);

    CHECK( ctx.continues_left < 0 );
    CHECK( ctx.longest_wait_ms <= 1000 );
    // The task spent its time waiting, at long intervals by now.
    CHECK( ctx.waited_ms > 900 * 1000 );
    CHECK( ctx.connects == 8 );
}

// The continue callback saw the task's state and the exit callback the error
// that ended it, and nothing said why the task reconnected, waited or dropped
// a message. The event callback is told.
TEST_CASE( "The MQTT task tells the event callback why" ) {
    char buff[1024];
    char mqtt_buff[256];
    kii_t kii;
    kii_init(&kii);
    khct::cb::MqttCtx mqtt_ctx;
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    kii_set_site(&kii, "api.kii.com");
    kii_set_app_id(&kii, "dummyAppID");
    kii_set_buff(&kii, buff, sizeof(buff));
    mqtt_ctx.set_buff(mqtt_buff, sizeof(mqtt_buff));
    kii_set_system(&kii, khct::cb::delay_only_system());
    mqtt_ctx.set_system(khct::cb::delay_only_system());
    kii._keep_alive_interval = 300;
    // A receive timeout below the keep-alive, which kmqtt needs to connect.
    mqtt_ctx.set_to_recv(15);
    strcpy(kii._author.author_id, "th.1");
    strcpy(kii._author.access_token, "tok");

    std::vector<std::pair<kii_mqtt_event_t, uint32_t>> events;
    kii_set_cb_mqtt_event(&kii, [](kii_mqtt_event_t event, uint32_t detail, void* userdata) {
        ((std::vector<std::pair<kii_mqtt_event_t, uint32_t>>*)userdata)->emplace_back(event, detail);
    }, &events);
    auto told = [&events](kii_mqtt_event_t event, uint32_t detail) {
        return events == std::vector<std::pair<kii_mqtt_event_t, uint32_t>>({ { event, detail } });
    };

    // Kii Cloud answers with http_resp, or doesn't connect without one.
    std::string http_resp;
    size_t http_pos = 0;
    khct::cb::HttpCtx http_ctx;
    http_ctx.on_connect = [&http_resp](void*, const char*, uint16_t) {
        return http_resp.empty() ? EBISU_SOCK_FAIL : EBISU_SOCK_OK;
    };
    http_ctx.on_send = [](void*, const char*, size_t length, size_t* out_sent_length) {
        *out_sent_length = length;
        return EBISU_SOCK_OK;
    };
    http_ctx.on_recv = [&http_resp, &http_pos](void*, char* buffer, size_t length_to_read, size_t* out_actual_length) {
        *out_actual_length = http_resp.copy(buffer, length_to_read, http_pos);
        http_pos += *out_actual_length;
        return EBISU_SOCK_OK;
    };
    http_ctx.on_close = [](void*) { return EBISU_SOCK_OK; };
    kii_set_http(&kii, http_ctx.http());

    bool send_ok = true;
    mqtt_ctx.on_connect = [](void*, const char*, uint16_t) { return EBISU_SOCK_OK; };
    mqtt_ctx.on_send = [&send_ok](void*, const char*, size_t length, size_t* out_sent_length) {
        *out_sent_length = length;
        return send_ok ? EBISU_SOCK_OK : EBISU_SOCK_FAIL;
    };
    mqtt_ctx.on_close = [](void*) { return EBISU_SOCK_OK; };
    size_t served = 0;

    khct::cb::PushCtx push_ctx;
    push_ctx.on_push = [](const kii_mqtt_message_t*) {};
    kii_set_cb_mqtt_message(&kii, khct::cb::cb_push, &push_ctx);

    mqtt_state_t state;
    _init_mqtt_state(&kii, &state);
    strcpy(state.ins_id.id, "ins.1");
    strcpy(state.endpoint.host, "broker");
    strcpy(state.endpoint.topic, "dummyTopic");
    strcpy(state.endpoint.username, "dummyUser");
    strcpy(state.endpoint.password, "dummyPassword");

    SECTION("installing push refused, with the status") {
        http_resp = http_response("503 Service Unavailable", "{}");
        _mqtt_state_install_push(&state);
        CHECK( told(KII_MQTT_EVENT_INSTALL_FAILED, 503) );
    }

    SECTION("installing push without a response") {
        _mqtt_state_install_push(&state);
        CHECK( told(KII_MQTT_EVENT_INSTALL_FAILED, 0) );
    }

    SECTION("getting the endpoint refused") {
        http_resp = http_response("404 Not Found", "{}");
        _mqtt_state_get_endpoint(&state);
        CHECK( state.info.task_state == KII_MQTT_ST_ERR_EXIT );
        CHECK( told(KII_MQTT_EVENT_ENDPOINT_FAILED, 404) );
    }

    SECTION("connecting failed, counted") {
        mqtt_ctx.on_connect = [](void*, const char*, uint16_t) { return EBISU_SOCK_FAIL; };
        _mqtt_state_sock_connect(&state);
        _mqtt_state_sock_connect(&state);
        CHECK( events == std::vector<std::pair<kii_mqtt_event_t, uint32_t>>({
                { KII_MQTT_EVENT_CONNECT_FAILED, 1 }, { KII_MQTT_EVENT_CONNECT_FAILED, 2 } }) );
    }

    // A send or a receive that failed is told with the step the task was in:
    // connecting, which sends CONNECT and reads CONNACK; subscribing, which
    // sends SUBSCRIBE and reads SUBACK; or waiting, which sends PINGREQ, and
    // reads a message and acknowledges it.
    SECTION("sending CONNECT failed") {
        send_ok = false;
        ready_to_connect(&state, mqtt_ctx);
        _mqtt_state_sock_connect(&state);
        CHECK( told(KII_MQTT_EVENT_SEND_FAILED, KII_MQTT_ST_SOCK_CONNECT) );
    }

    SECTION("CONNACK accepting, and refusing, with its code") {
        serve_stream(mqtt_ctx, std::string("\x20\x02\x00\x00", 4), served);
        ready_to_connect(&state, mqtt_ctx);
        _mqtt_state_sock_connect(&state);
        CHECK( told(KII_MQTT_EVENT_CONNACK, 0) );
        _mqtt_state_reconnect(&state);
        events.clear();
        served = 0;
        serve_stream(mqtt_ctx, std::string("\x20\x02\x00\x05", 4), served);
        ready_to_connect(&state, mqtt_ctx);
        _mqtt_state_sock_connect(&state);
        CHECK( told(KII_MQTT_EVENT_CONNACK, 5) );
    }

    SECTION("something else in place of CONNACK") {
        serve_stream(mqtt_ctx, std::string("\x90\x03\x00\x01\x00", 5), served);
        ready_to_connect(&state, mqtt_ctx);
        _mqtt_state_sock_connect(&state);
        CHECK( told(KII_MQTT_EVENT_UNEXPECTED_PACKET, 0x90) );
    }

    SECTION("no CONNACK") {
        serve_stream(mqtt_ctx, "", served);
        ready_to_connect(&state, mqtt_ctx);
        _mqtt_state_sock_connect(&state);
        CHECK( told(KII_MQTT_EVENT_RECV_FAILED, KII_MQTT_ST_SOCK_CONNECT) );
    }

    SECTION("sending SUBSCRIBE failed") {
        send_ok = false;
        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_SUBACK);
        _mqtt_state_recv_suback(&state);
        CHECK( told(KII_MQTT_EVENT_SEND_FAILED, KII_MQTT_ST_RECV_SUBACK) );
    }

    SECTION("SUBACK granting, and refusing, with its code") {
        kii_set_mqtt_qos(&kii, KII_MQTT_QOS_1);
        serve_stream(mqtt_ctx, std::string("\x90\x03\x00\x01\x01", 5), served);
        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_SUBACK);
        _mqtt_state_recv_suback(&state);
        CHECK( told(KII_MQTT_EVENT_SUBACK, 1) );
        events.clear();
        served = 0;
        serve_stream(mqtt_ctx, std::string("\x90\x03\x00\x01\x80", 5), served);
        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_SUBACK);
        _mqtt_state_recv_suback(&state);
        CHECK( told(KII_MQTT_EVENT_SUBACK, 0x80) );
    }

    SECTION("SUBACK for another subscription") {
        serve_stream(mqtt_ctx, std::string("\x90\x03\x00\x02\x00", 5), served);
        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_SUBACK);
        _mqtt_state_recv_suback(&state);
        CHECK( state.info.task_state == KII_MQTT_ST_RECONNECT );
        CHECK( told(KII_MQTT_EVENT_UNEXPECTED_PACKET, 0x90) );
    }

    SECTION("the broker closing the connection") {
        mqtt_ctx.on_recv = [](void*, char*, size_t, size_t* out_actual_length) {
            *out_actual_length = 0;
            return EBISU_SOCK_OK;
        };
        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        _mqtt_state_recv_ready(&state);
        CHECK( told(KII_MQTT_EVENT_CLOSED_BY_BROKER, 0) );
    }

    SECTION("a packet cut off while waiting") {
        serve_stream(mqtt_ctx, std::string("\x30", 1), served);
        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        _mqtt_state_recv_ready(&state);
        CHECK( told(KII_MQTT_EVENT_RECV_FAILED, KII_MQTT_ST_RECV_READY) );
    }

    SECTION("the connection lost while waiting") {
        serve_stream(mqtt_ctx, "", served);
        mqtt_ctx.on_recv_timed_out = [](void*) { return false; };
        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        _mqtt_state_recv_ready(&state);
        CHECK( told(KII_MQTT_EVENT_RECV_FAILED, KII_MQTT_ST_RECV_READY) );
    }

    SECTION("a receive timing out while waiting is no event") {
        serve_stream(mqtt_ctx, "", served);
        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        _mqtt_state_recv_ready(&state);
        CHECK( events.empty() );
    }

    // The next PINGREQ due, with the last one's PINGRESP not come, after the
    // client received once more for it, as it does on a socket that can't
    // tell whether something has come.
    SECTION("an unanswered PINGREQ, with the keep-alive") {
        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        mqtt_ctx.kmqtt._pingresp_received = false;
        mqtt_ctx.kmqtt._pingresp_sought = true;
        mqtt_ctx.kmqtt._elapsed_ms = (kii._keep_alive_interval + 1) * 1000;
        _mqtt_state_recv_ready(&state);
        CHECK( told(KII_MQTT_EVENT_PING_TIMEOUT, 300) );
    }

    SECTION("sending PINGREQ failed") {
        send_ok = false;
        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        mqtt_ctx.kmqtt._elapsed_ms = (kii._keep_alive_interval + 1) * 1000;
        _mqtt_state_recv_ready(&state);
        CHECK( told(KII_MQTT_EVENT_SEND_FAILED, KII_MQTT_ST_RECV_READY) );
    }

    SECTION("a message too large, with its length") {
        const std::string packet = publish_packet("dummyTopic", std::string(300, 'x'));
        serve_stream(mqtt_ctx, packet, served);
        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        _mqtt_state_recv_ready(&state);
        CHECK( state.info.task_state == KII_MQTT_ST_RECV_READY );
        CHECK( told(KII_MQTT_EVENT_MESSAGE_TOO_LARGE, 2 + 10 + 300) );
    }

    SECTION("a message whose topic doesn't fit, with its length") {
        serve_stream(mqtt_ctx, std::string("\x30\x04\x00\x09" "ab", 6), served);
        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        _mqtt_state_recv_ready(&state);
        CHECK( state.info.task_state == KII_MQTT_ST_RECONNECT );
        CHECK( told(KII_MQTT_EVENT_MESSAGE_MALFORMED, 4) );
    }

    // Nothing to read was taken for a failed receive: KII_MQTT_EVENT_RECV_FAILED,
    // with a socket whose last error meant nothing.
    SECTION("a message too short to hold its topic's length, with its length") {
        const std::string packet = GENERATE(std::string("\x30\x00", 2), std::string("\x30\x01\x00", 3));
        serve_stream(mqtt_ctx, packet, served);
        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        _mqtt_state_recv_ready(&state);
        CHECK( state.info.task_state == KII_MQTT_ST_RECONNECT );
        CHECK( told(KII_MQTT_EVENT_MESSAGE_MALFORMED, (uint32_t)packet.size() - 2) );
    }

    SECTION("a message handed over is no event") {
        serve_stream(mqtt_ctx, publish_packet("dummyTopic", "{}"), served);
        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        _mqtt_state_recv_ready(&state);
        CHECK( events.empty() );
    }

    SECTION("a message at QoS 2") {
        serve_stream(mqtt_ctx, publish_qos1_packet("dummyTopic", 7, "{}", 0x34), served);
        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        _mqtt_state_recv_ready(&state);
        CHECK( told(KII_MQTT_EVENT_UNEXPECTED_PACKET, 0x34) );
    }

    SECTION("sending PUBACK failed") {
        send_ok = false;
        serve_stream(mqtt_ctx, publish_qos1_packet("dummyTopic", 7, "{}"), served);
        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        _mqtt_state_recv_ready(&state);
        CHECK( told(KII_MQTT_EVENT_SEND_FAILED, KII_MQTT_ST_RECV_READY) );
    }

    SECTION("without a callback, nothing is told") {
        kii_set_cb_mqtt_event(&kii, NULL, NULL);
        send_ok = false;
        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        mqtt_ctx.kmqtt._elapsed_ms = (kii._keep_alive_interval + 1) * 1000;
        _mqtt_state_recv_ready(&state);
        CHECK( state.info.task_state == KII_MQTT_ST_RECONNECT );
        CHECK( events.empty() );
    }
}

// Why a connection failed, which kmqtt has from its socket's last_error and
// another MQTT client from its own library, reaches the event callback the
// same: from kii_get_mqtt_sock_error(), asked there.
TEST_CASE( "The MQTT task's event callback can ask why the connection failed" ) {
    char mqtt_buff[256];
    kii_t kii;
    kii_init(&kii);
    khct::cb::MqttCtx mqtt_ctx;
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    mqtt_ctx.set_buff(mqtt_buff, sizeof(mqtt_buff));
    kii_set_system(&kii, khct::cb::delay_only_system());
    mqtt_ctx.set_system(khct::cb::delay_only_system());
    kii._keep_alive_interval = 300;
    mqtt_ctx.set_to_recv(15);

    struct Told {
        kii_t* kii;
        kii_mqtt_event_t event;
        ebisu_sock_error_t why;
        long detail;
        int times;
    } told = { &kii, KII_MQTT_EVENT_CONNACK, EBISU_SOCK_ERROR_NONE, 0, 0 };
    kii_set_cb_mqtt_event(&kii, [](kii_mqtt_event_t event, uint32_t, void* userdata) {
        Told* t = (Told*)userdata;
        t->event = event;
        t->why = kii_get_mqtt_sock_error(t->kii, &t->detail);
        ++t->times;
    }, &told);

    mqtt_state_t state;
    _init_mqtt_state(&kii, &state);

    SECTION("kmqtt's socket refusing to connect") {
        mqtt_ctx.on_connect = [](void*, const char*, uint16_t) { return EBISU_SOCK_FAIL; };
        mqtt_ctx.on_last_error = [](long* out_detail) {
            *out_detail = ECONNREFUSED;
            return EBISU_SOCK_ERROR_CONNECT;
        };
        ready_to_connect(&state, mqtt_ctx);
        _mqtt_state_sock_connect(&state);
        CHECK( told.times == 1 );
        CHECK( told.event == KII_MQTT_EVENT_CONNECT_FAILED );
        CHECK( told.why == EBISU_SOCK_ERROR_CONNECT );
        CHECK( told.detail == ECONNREFUSED );
    }

    SECTION("kmqtt's socket failing to send CONNECT") {
        mqtt_ctx.on_send = [](void*, const char*, size_t, size_t*) { return EBISU_SOCK_FAIL; };
        mqtt_ctx.on_last_error = [](long* out_detail) {
            *out_detail = EPIPE;
            return EBISU_SOCK_ERROR_CLOSED;
        };
        ready_to_connect(&state, mqtt_ctx);
        _mqtt_state_sock_connect(&state);
        CHECK( told.times == 1 );
        CHECK( told.event == KII_MQTT_EVENT_SEND_FAILED );
        CHECK( told.why == EBISU_SOCK_ERROR_CLOSED );
        CHECK( told.detail == EPIPE );
    }

    SECTION("kmqtt's socket failing to receive CONNACK") {
        mqtt_ctx.on_recv = [](void*, char*, size_t, size_t*) { return EBISU_SOCK_FAIL; };
        mqtt_ctx.on_recv_timed_out = [](void*) { return false; };
        mqtt_ctx.on_last_error = [](long* out_detail) {
            *out_detail = 20;
            return EBISU_SOCK_ERROR_TLS;
        };
        ready_to_connect(&state, mqtt_ctx);
        _mqtt_state_sock_connect(&state);
        CHECK( told.times == 1 );
        CHECK( told.event == KII_MQTT_EVENT_RECV_FAILED );
        CHECK( told.why == EBISU_SOCK_ERROR_TLS );
        CHECK( told.detail == 20 );
    }

    SECTION("a client of another kind, then one that can't tell") {
        static int calls;
        calls = 0;
        mqtt_ctx.mqtt_ops.connect = [](ebisu_mqtt_t*, const ebisu_mqtt_connect_t*,
                ebisu_mqtt_status_t* status) {
            status->connack = -1;
            status->session_present = false;
            status->detail = 0;
            // A certificate expired, the first time, and nothing said after.
            status->sock_error = ++calls == 1 ? EBISU_SOCK_ERROR_VERIFY : EBISU_SOCK_ERROR_NONE;
            status->sock_error_detail = calls == 1 ? 10 : 0;
            status->waited_ms = 0;
            return EBISU_MQTT_ERR_CONNECT;
        };
        ready_to_connect(&state, mqtt_ctx);
        _mqtt_state_sock_connect(&state);
        CHECK( told.times == 1 );
        CHECK( told.event == KII_MQTT_EVENT_CONNECT_FAILED );
        CHECK( told.why == EBISU_SOCK_ERROR_VERIFY );
        CHECK( told.detail == 10 );
        _mqtt_state_sock_connect(&state);
        CHECK( told.times == 2 );
        CHECK( told.why == EBISU_SOCK_ERROR_NONE );
        CHECK( told.detail == 0 );
    }
}

// The task estimated the time since its last packet by adding up its waits and
// receive timeouts, so time spent elsewhere, such as in the push callback, went
// uncounted, and a receive that returned at once counted for its whole timeout.
// With a monotonic clock in the system, the keep-alive is timed by it.
// The task sent the next PINGREQ when it was due, unless the last one's
// PINGRESP hadn't been read, and then took the connection for lost: even with
// the PINGRESP there to read, come behind a message. A message whose callback
// ran long made it so with a clock; without one, any message, as it counts for
// the whole receive timeout.
TEST_CASE( "A PINGRESP behind other packets is read before the connection is taken for lost" ) {
    char mqtt_buff[256];
    kii_t kii;
    kii_init(&kii);
    khct::cb::MqttCtx mqtt_ctx;
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    mqtt_ctx.set_buff(mqtt_buff, sizeof(mqtt_buff));
    strcpy(kii._author.author_id, "th.1");
    uint64_t now_ms = 0;
    khct::cb::SystemCtx sys;
    sys.on_monotonic_ms = [&now_ms]() { return now_ms; };
    sys.on_delay_ms = [&now_ms](uint32_t ms) { now_ms += ms; };
    kii_set_system(&kii, sys.system());
    mqtt_ctx.set_system(sys.system());
    khct::cb::PushCtx push_ctx;
    int pushed = 0;
    push_ctx.on_push = [&pushed](const kii_mqtt_message_t*) { ++pushed; };
    kii_set_cb_mqtt_message(&kii, khct::cb::cb_push, &push_ctx);
    std::vector<kii_mqtt_event_t> events;
    kii_set_cb_mqtt_event(&kii, [](kii_mqtt_event_t event, uint32_t, void* userdata) {
        ((std::vector<kii_mqtt_event_t>*)userdata)->push_back(event);
    }, &events);

    std::string sent;
    mqtt_ctx.on_send = [&sent](void*, const char* buffer, size_t length, size_t* out_sent_length) {
        sent.append(buffer, length);
        *out_sent_length = length;
        return EBISU_SOCK_OK;
    };
    std::deque<std::string> to_task;
    mqtt_ctx.on_recv = [&to_task](void*, char* buffer, size_t length_to_read, size_t* out_actual_length) {
        if (to_task.empty()) {
            return EBISU_SOCK_FAIL;
        }
        std::string& next = to_task.front();
        *out_actual_length = next.copy(buffer, length_to_read);
        next.erase(0, *out_actual_length);
        if (next.empty()) {
            to_task.pop_front();
        }
        return EBISU_SOCK_OK;
    };
    mqtt_ctx.on_recv_timed_out = [](void*) { return true; };

    const std::string pingreq("\xc0\x00", 2);
    const std::string pingresp("\xd0\x00", 2);
    const std::string message = publish_packet("devices/1/in", "x");
    mqtt_state_t state;
    // Connected, subscribed, and the first PINGREQ just sent, as the task does
    // once the keep-alive less the receive timeout is over.
    auto pinged = [&](uint16_t keep_alive, uint32_t to_recv) {
        mqtt_ctx.set_to_recv(to_recv);
        kii._keep_alive_interval = keep_alive;
        _init_mqtt_state(&kii, &state);
        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        // PINGREQ due, by the clock or without one: the client's wait sends
        // it.
        const uint32_t due_ms = (to_recv < keep_alive ? keep_alive - to_recv : keep_alive) * 1000 + 1;
        mqtt_ctx.kmqtt._elapsed_ms = due_ms;
        mqtt_ctx.kmqtt._elapsed_since_ms = now_ms - due_ms;
        _mqtt_state_recv_ready(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECV_READY );
        REQUIRE( sent == pingreq );
        sent.clear();
    };
    // Runs states until the connection is given up, a PINGREQ is sent, or n
    // states have run.
    auto run = [&](int n) {
        for (int i = 0; i < n && state.info.task_state != KII_MQTT_ST_RECONNECT &&
                sent.empty(); ++i) {
            mqtt_state_handlers[state.info.task_state](&state);
        }
    };

    SECTION("behind a message whose callback ran long") {
        pinged(30, 5);
        push_ctx.on_push = [&](const kii_mqtt_message_t*) { ++pushed; now_ms += 30000; };
        to_task.push_back(message + pingresp);
        run(6);
        CHECK( pushed == 1 );
        CHECK( to_task.empty() );
        CHECK( events.empty() );
        // Its PINGRESP read, the next PINGREQ, overdue, goes at once.
        CHECK( sent == pingreq );
    }

    SECTION("behind a message, without a clock") {
        sys.ops.monotonic_ms = nullptr;
        pinged(30, 20);
        to_task.push_back(message + pingresp);
        run(6);
        CHECK( pushed == 1 );
        CHECK( to_task.empty() );
        CHECK( events.empty() );
        CHECK( now_ms < 2000 );
    }

    SECTION("with a socket that can wait, whatever has come is read first") {
        mqtt_ctx.ops.recv_wait = khct::cb::mock_recv_wait;
        mqtt_ctx.on_recv_wait = [&to_task](uint32_t) { return !to_task.empty(); };
        pinged(30, 5);
        push_ctx.on_push = [&](const kii_mqtt_message_t*) { ++pushed; now_ms += 30000; };
        to_task.push_back(message + message + pingresp);
        run(10);
        CHECK( pushed == 2 );
        CHECK( to_task.empty() );
        CHECK( events.empty() );
        CHECK( sent == pingreq );
    }

    SECTION("none coming, the connection is still taken for lost") {
        SECTION("once a receive has found nothing") {
            pinged(30, 5);
            now_ms += 30000;
            run(6);
        }
        SECTION("at once, with a socket that can wait and has nothing") {
            mqtt_ctx.ops.recv_wait = khct::cb::mock_recv_wait;
            mqtt_ctx.on_recv_wait = [](uint32_t) { return false; };
            pinged(30, 5);
            now_ms += 30000;
            run(2);
        }
        CHECK( state.info.task_state == KII_MQTT_ST_RECONNECT );
        CHECK( events == std::vector<kii_mqtt_event_t>({ KII_MQTT_EVENT_PING_TIMEOUT }) );
        CHECK( sent.empty() );
    }
}

TEST_CASE( "The MQTT keep-alive is timed by the system's monotonic clock" ) {
    char mqtt_buff[1024];
    kii_t kii;
    kii_init(&kii);
    khct::cb::MqttCtx mqtt_ctx;
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    mqtt_ctx.set_buff(mqtt_buff, sizeof(mqtt_buff));
    kii._keep_alive_interval = 300;
    mqtt_ctx.set_to_recv(15);
    // PINGREQ is due 285 seconds after the last packet: the keep-alive less
    // the time a receive may take.
    const uint64_t due_ms = 285 * 1000;


    uint64_t now_ms = 1000;
    khct::cb::SystemCtx sys;
    sys.on_monotonic_ms = [&now_ms] { return now_ms; };
    kii_set_system(&kii, sys.system());
    mqtt_ctx.set_system(sys.system());

    khct::cb::PushCtx push_ctx;
    kii_set_cb_mqtt_message(&kii, khct::cb::cb_push, &push_ctx);

    // The client's wait sends PINGREQ once it is due.
    const std::string pingreq("\xc0\x00", 2);
    std::string sent;
    mqtt_ctx.on_send = [&sent](void*, const char* buffer, size_t length, size_t* out) {
        sent.append(buffer, length);
        *out = length;
        return EBISU_SOCK_OK;
    };

    mqtt_state_t state;
    _init_mqtt_state(&kii, &state);

    SECTION("time spent in the push callback counts") {
        const std::string message = std::string("\x00\x05topic", 7) + "{}";
        std::istringstream in(std::string("\x30", 1) + (char)message.size() + message);
        mqtt_ctx.on_recv = [&in](void*, char* buffer, size_t length, size_t* out) {
            *out = in.read(buffer, length).gcount();
            REQUIRE( *out > 0 );
            return EBISU_SOCK_OK;
        };
        push_ctx.on_push = [&now_ms, due_ms](const kii_mqtt_message_t*) { now_ms += due_ms + 1; };

        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        _mqtt_state_recv_ready(&state);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECV_READY );
        REQUIRE( sent.empty() );

        // Due now, rather than after another receive.
        _mqtt_state_recv_ready(&state);
        CHECK( state.info.task_state == KII_MQTT_ST_RECV_READY );
        CHECK( sent == pingreq );
    }

    SECTION("a receive that returns at once counts for no more than it took") {
        int receives = 0;
        mqtt_ctx.on_recv = [&receives](void*, char*, size_t, size_t*) {
            ++receives;
            return EBISU_SOCK_AGAIN;
        };
        // Each counted for the receive timeout and the wait after it, 16
        // seconds, which 20 of them take past the keep-alive.
        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        for (int i = 0; i < 20; ++i) {
            INFO("receive " << i);
            _mqtt_state_recv_ready(&state);
            REQUIRE( state.info.task_state == KII_MQTT_ST_RECV_READY );
        }
        CHECK( receives == 20 );
        CHECK( sent.empty() );

        now_ms += due_ms + 1;
        _mqtt_state_recv_ready(&state);
        CHECK( state.info.task_state == KII_MQTT_ST_RECV_READY );
        CHECK( sent == pingreq );
        CHECK( receives == 20 );
    }

    SECTION("the keep-alive counts from CONNECT") {
        // Waiting between attempts to connect, which the clock goes on through.
        now_ms += 600 * 1000;
        strcpy(state.endpoint.topic, "topic");
        strcpy(state.endpoint.username, "user");
        strcpy(state.endpoint.password, "password");
        connect_accepted(&state, mqtt_ctx);
        REQUIRE( state.info.task_state == KII_MQTT_ST_RECV_SUBACK );
        sent.clear();

        int receives = 0;
        mqtt_ctx.on_recv = [&receives](void*, char*, size_t, size_t*) {
            ++receives;
            return EBISU_SOCK_AGAIN;
        };
        // Subscribed, as the next step leaves it.
        state.info.task_state = KII_MQTT_ST_RECV_READY;
        _mqtt_state_recv_ready(&state);
        CHECK( state.info.task_state == KII_MQTT_ST_RECV_READY );
        CHECK( receives == 1 );
        CHECK( sent.empty() );

        now_ms += due_ms + 1;
        _mqtt_state_recv_ready(&state);
        CHECK( state.info.task_state == KII_MQTT_ST_RECV_READY );
        CHECK( sent == pingreq );
        CHECK( receives == 1 );
    }
}

// CONNACK was read as 2 bytes after its fixed header, SUBACK as 3 and PINGRESP
// as none, whatever remaining length the fixed header gave. After one that gave
// another, the task read the next packet from the wrong byte, or the next
// packet's bytes as the rest of this one.
// What the task tells the event callback goes to kii's logger too, so that
// an application logging what ebisu does needn't turn events into lines.
// Built without logging, it logs nothing.
TEST_CASE( "The MQTT task logs each event to kii's logger, and kii's khc logs to it" ) {
    char buff[1024];
    char mqtt_buff[256];
    kii_t kii;
    kii_init(&kii);
    khct::cb::MqttCtx mqtt_ctx;
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    kii_set_site(&kii, "api.kii.com");
    kii_set_app_id(&kii, "dummyAppID");
    kii_set_buff(&kii, buff, sizeof(buff));
    mqtt_ctx.set_buff(mqtt_buff, sizeof(mqtt_buff));
    kii_set_system(&kii, khct::cb::delay_only_system());
    mqtt_ctx.set_system(khct::cb::delay_only_system());
    kii._keep_alive_interval = 300;
    // A receive timeout below the keep-alive, which kmqtt needs to connect.
    mqtt_ctx.set_to_recv(15);
    strcpy(kii._author.author_id, "th.1");
    strcpy(kii._author.access_token, "the-access-token");
    khct::cb::LoggerCtx log;
    CHECK( kii._logger == nullptr );
    kii_set_logger(&kii, log.get());
    CHECK( kii._logger == log.get() );

    khct::cb::HttpCtx http_ctx;
    http_ctx.on_connect = [](void*, const char*, uint16_t) { return EBISU_SOCK_FAIL; };
    kii_set_http(&kii, http_ctx.http());
    // The requests are logged by khc, where the application has it log.
    khc_set_logger(&http_ctx.khc, log.get());
    mqtt_ctx.on_connect = [](void*, const char*, uint16_t) { return EBISU_SOCK_FAIL; };
    mqtt_ctx.on_send = [](void*, const char*, size_t length, size_t* out_sent_length) {
        *out_sent_length = length;
        return EBISU_SOCK_OK;
    };
    mqtt_ctx.on_close = [](void*) { return EBISU_SOCK_OK; };

    mqtt_state_t state;
    _init_mqtt_state(&kii, &state);
    strcpy(state.ins_id.id, "ins.1");
    strcpy(state.endpoint.host, "broker");
    strcpy(state.endpoint.topic, "dummyTopic");
    strcpy(state.endpoint.username, "dummyUser");
    strcpy(state.endpoint.password, "dummyPassword");

#ifndef EBISU_NO_LOG
    size_t served = 0;
    typedef khct::cb::LoggerCtx::Lines Lines;

    SECTION("a request that failed, as khc logs it, then the event") {
        _mqtt_state_install_push(&state);
        REQUIRE( log.lines.size() == 2 );
        CHECK( log.lines[0].first == EBISU_LOG_WARNING );
        CHECK( log.lines[0].second.find("failed: KHC_ERR_SOCK_CONNECT") != std::string::npos );
        CHECK( log.lines[1] == std::make_pair(EBISU_LOG_WARNING,
                std::string("MQTT task: KII_MQTT_EVENT_INSTALL_FAILED, detail 0")) );
        CHECK_FALSE( log.mentions("the-access-token") );
    }

    SECTION("connecting failed, as a warning") {
        _mqtt_state_sock_connect(&state);
        CHECK( log.lines == Lines{
            { EBISU_LOG_WARNING, "MQTT task: KII_MQTT_EVENT_CONNECT_FAILED, detail 1" } } );
    }

    SECTION("CONNACK accepting as information, and refusing as a warning") {
        // Connecting, CONNECT and CONNACK are one step.
        mqtt_ctx.on_connect = [](void*, const char*, uint16_t) { return EBISU_SOCK_OK; };
        serve_stream(mqtt_ctx, std::string("\x20\x02\x00\x00", 4), served);
        ready_to_connect(&state, mqtt_ctx);
        _mqtt_state_sock_connect(&state);
        _mqtt_state_reconnect(&state);
        served = 0;
        serve_stream(mqtt_ctx, std::string("\x20\x02\x00\x05", 4), served);
        ready_to_connect(&state, mqtt_ctx);
        _mqtt_state_sock_connect(&state);
        CHECK( log.lines == Lines{
            { EBISU_LOG_INFO, "MQTT task: KII_MQTT_EVENT_CONNACK, detail 0" },
            { EBISU_LOG_WARNING, "MQTT task: KII_MQTT_EVENT_CONNACK, detail 5" } } );
    }

    SECTION("SUBACK granting as information, and refusing as a warning") {
        kii_set_mqtt_qos(&kii, KII_MQTT_QOS_1);
        serve_stream(mqtt_ctx, std::string("\x90\x03\x00\x01\x01", 5), served);
        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_SUBACK);
        _mqtt_state_recv_suback(&state);
        served = 0;
        serve_stream(mqtt_ctx, std::string("\x90\x03\x00\x01\x80", 5), served);
        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_SUBACK);
        _mqtt_state_recv_suback(&state);
        CHECK( log.lines == Lines{
            { EBISU_LOG_INFO, "MQTT task: KII_MQTT_EVENT_SUBACK, detail 1" },
            { EBISU_LOG_WARNING, "MQTT task: KII_MQTT_EVENT_SUBACK, detail 128" } } );
    }

#else
    SECTION("nothing, built without logging") {
        _mqtt_state_install_push(&state);
        _mqtt_state_sock_connect(&state);
        CHECK( log.lines.empty() );
    }
#endif

    SECTION("nothing without a logger") {
        kii_set_logger(&kii, nullptr);
        CHECK( kii._logger == nullptr );
        _mqtt_state_sock_connect(&state);
        CHECK( log.lines.empty() );
    }
}

TEST_CASE( "CONNACK, SUBACK and PINGRESP of another length are refused" ) {
    char mqtt_buff[256];
    kii_t kii;
    kii_init(&kii);
    khct::cb::MqttCtx mqtt_ctx;
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    mqtt_ctx.set_buff(mqtt_buff, sizeof(mqtt_buff));
    kii_set_system(&kii, khct::cb::delay_only_system());
    mqtt_ctx.set_system(khct::cb::delay_only_system());
    kii._keep_alive_interval = 300;
    // A receive timeout below the keep-alive, which kmqtt needs to connect.
    mqtt_ctx.set_to_recv(15);

    std::vector<std::pair<kii_mqtt_event_t, uint32_t>> events;
    kii_set_cb_mqtt_event(&kii, [](kii_mqtt_event_t event, uint32_t detail, void* userdata) {
        ((std::vector<std::pair<kii_mqtt_event_t, uint32_t>>*)userdata)->emplace_back(event, detail);
    }, &events);

    size_t served = 0;

    int pushes = 0;
    khct::cb::PushCtx push_ctx;
    push_ctx.on_push = [&pushes](const kii_mqtt_message_t*) { ++pushes; };
    kii_set_cb_mqtt_message(&kii, khct::cb::cb_push, &push_ctx);

    mqtt_state_t state;
    _init_mqtt_state(&kii, &state);

    // Each followed by a packet the task would take, and the length of its
    // fixed header, all that is to be read of it.
    struct Packet {
        std::string bytes;
        size_t header;
    };
    const std::string suback("\x90\x03\x00\x01\x00", 5);
    const std::string publish = publish_packet("topic", "message");

    SECTION("CONNACK") {
        const Packet connacks[] = {
            { std::string("\x20\x00", 2), 2 },
            { std::string("\x20\x01\x00", 3), 2 },
            { std::string("\x20\x03\x00\x00\x00", 5), 2 },
            { std::string("\x20\x7f", 2) + std::string(127, '\0'), 2 },
            { std::string("\x20\x80\x01", 3) + std::string(128, '\0'), 3 },
        };
        for (const Packet& connack : connacks) {
            INFO("remaining length " << (int)(unsigned char)connack.bytes[1]);
            events.clear();
            served = 0;
            serve_stream(mqtt_ctx, connack.bytes + suback, served);
            ready_to_connect(&state, mqtt_ctx);
            _mqtt_state_sock_connect(&state);
            CHECK( state.info.task_state == KII_MQTT_ST_RECONNECT );
            CHECK( mqtt_ctx.kmqtt._mqtt_connected == false );
            CHECK( served == connack.header );
            CHECK( events == std::vector<std::pair<kii_mqtt_event_t, uint32_t>>({
                    { KII_MQTT_EVENT_UNEXPECTED_PACKET, 0x20 } }) );
        }
        // One of 2 is still taken, and nothing after it read.
        events.clear();
        served = 0;
        serve_stream(mqtt_ctx, std::string("\x20\x02\x00\x00", 4) + suback, served);
        ready_to_connect(&state, mqtt_ctx);
        _mqtt_state_sock_connect(&state);
        CHECK( state.info.task_state == KII_MQTT_ST_RECV_SUBACK );
        CHECK( served == 4 );
    }

    SECTION("SUBACK") {
        const Packet subacks[] = {
            { std::string("\x90\x00", 2), 2 },
            { std::string("\x90\x02\x00\x01", 4), 2 },
            { std::string("\x90\x04\x00\x01\x00\x00", 6), 2 },
            // Two return codes, for two topics where the task subscribed one.
            { std::string("\x90\x04\x00\x01\x00\x01", 6), 2 },
            { std::string("\x90\x80\x01", 3) + std::string(128, '\0'), 3 },
        };
        for (const Packet& packet : subacks) {
            INFO("remaining length " << (int)(unsigned char)packet.bytes[1]);
            events.clear();
            served = 0;
            pushes = 0;
            serve_stream(mqtt_ctx, packet.bytes + publish, served);
            as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_SUBACK);
            _mqtt_state_recv_suback(&state);
            CHECK( state.info.task_state == KII_MQTT_ST_RECONNECT );
            CHECK( served == packet.header );
            CHECK( pushes == 0 );
            CHECK( events == std::vector<std::pair<kii_mqtt_event_t, uint32_t>>({
                    { KII_MQTT_EVENT_UNEXPECTED_PACKET, 0x90 } }) );
        }
        events.clear();
        served = 0;
        serve_stream(mqtt_ctx, suback + publish, served);
        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_SUBACK);
        _mqtt_state_recv_suback(&state);
        CHECK( state.info.task_state == KII_MQTT_ST_RECV_READY );
        CHECK( served == suback.length() );
    }

    SECTION("PINGRESP") {
        const Packet pingresps[] = {
            // What follows would have been read as a PUBLISH's fixed header.
            { std::string("\xd0\x01\x30", 3), 2 },
            { std::string("\xd0\x02\x00\x00", 4), 2 },
            { std::string("\xd0\x80\x01", 3) + std::string(128, '\0'), 3 },
        };
        for (const Packet& packet : pingresps) {
            INFO("remaining length " << (int)(unsigned char)packet.bytes[1]);
            events.clear();
            served = 0;
            pushes = 0;
            serve_stream(mqtt_ctx, packet.bytes + publish, served);
            as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
            mqtt_ctx.kmqtt._pingresp_received = false;
            _mqtt_state_recv_ready(&state);
            CHECK( state.info.task_state == KII_MQTT_ST_RECONNECT );
            CHECK( mqtt_ctx.kmqtt._pingresp_received == false );
            CHECK( served == packet.header );
            CHECK( events == std::vector<std::pair<kii_mqtt_event_t, uint32_t>>({
                    { KII_MQTT_EVENT_UNEXPECTED_PACKET, 0xd0 } }) );
        }
        // One of 0 is still taken, and the message after it read.
        events.clear();
        served = 0;
        pushes = 0;
        serve_stream(mqtt_ctx, std::string("\xd0\x00", 2) + publish, served);
        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        mqtt_ctx.kmqtt._pingresp_received = false;
        _mqtt_state_recv_ready(&state);
        CHECK( state.info.task_state == KII_MQTT_ST_RECV_READY );
        CHECK( mqtt_ctx.kmqtt._pingresp_received == true );
        _mqtt_state_recv_ready(&state);
        CHECK( state.info.task_state == KII_MQTT_ST_RECV_READY );
        CHECK( pushes == 1 );
        CHECK( served == 2 + publish.length() );
        CHECK( events.empty() );
    }
}

namespace {

// Well-formed UTF-8 as the Unicode Standard's table 3-7 has it, written out
// another way than the task checks it, with none of what a PUBLISH's topic may
// not hold: U+0000, and the wildcards + and #.
bool is_publish_topic(const std::string& topic)
{
    if (topic.empty()) {
        return false;
    }
    const struct {
        unsigned char first_min, first_max, second_min, second_max;
        size_t length;
    } rows[] = {
        { 0x01, 0x7f, 0, 0, 1 },
        { 0xc2, 0xdf, 0x80, 0xbf, 2 },
        { 0xe0, 0xe0, 0xa0, 0xbf, 3 },
        { 0xe1, 0xec, 0x80, 0xbf, 3 },
        { 0xed, 0xed, 0x80, 0x9f, 3 },
        { 0xee, 0xef, 0x80, 0xbf, 3 },
        { 0xf0, 0xf0, 0x90, 0xbf, 4 },
        { 0xf1, 0xf3, 0x80, 0xbf, 4 },
        { 0xf4, 0xf4, 0x80, 0x8f, 4 },
    };
    size_t i = 0;
    while (i < topic.size()) {
        const unsigned char c = (unsigned char)topic[i];
        if (c == '+' || c == '#') {
            return false;
        }
        size_t length = 0;
        for (const auto& row : rows) {
            if (row.first_min <= c && c <= row.first_max) {
                if (row.length > 1) {
                    if (topic.size() - i < row.length) {
                        return false;
                    }
                    const unsigned char second = (unsigned char)topic[i + 1];
                    if (second < row.second_min || row.second_max < second) {
                        return false;
                    }
                    for (size_t j = 2; j < row.length; ++j) {
                        const unsigned char next = (unsigned char)topic[i + j];
                        if (next < 0x80 || 0xbf < next) {
                            return false;
                        }
                    }
                }
                length = row.length;
                break;
            }
        }
        if (length == 0) {
            return false;
        }
        i += length;
    }
    return true;
}

}

// The task used to take what MQTT 3.1.1 doesn't allow a broker to send: a
// packet's type with other flags than it has, packets a client that only
// subscribed never gets, a remaining length written longer than it takes,
// CONNACK's reserved flags, a SUBACK granting a reserved or a higher QoS, DUP
// at QoS 0, a packet identifier of 0, and a topic that is empty, a wildcard or
// not UTF-8. It dropped some and went on, and took the rest. MQTT has the
// client close the connection on each.
TEST_CASE( "What MQTT doesn't allow a broker to send is refused" ) {
    char mqtt_buff[256];
    kii_t kii;
    kii_init(&kii);
    khct::cb::MqttCtx mqtt_ctx;
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    mqtt_ctx.set_buff(mqtt_buff, sizeof(mqtt_buff));
    kii_set_system(&kii, khct::cb::delay_only_system());
    mqtt_ctx.set_system(khct::cb::delay_only_system());
    kii._keep_alive_interval = 300;
    // A receive timeout below the keep-alive, which kmqtt needs to connect.
    mqtt_ctx.set_to_recv(15);

    std::vector<std::pair<kii_mqtt_event_t, uint32_t>> events;
    kii_set_cb_mqtt_event(&kii, [](kii_mqtt_event_t event, uint32_t detail, void* userdata) {
        ((std::vector<std::pair<kii_mqtt_event_t, uint32_t>>*)userdata)->emplace_back(event, detail);
    }, &events);
    auto told = [&events](kii_mqtt_event_t event, uint32_t detail) {
        return events == std::vector<std::pair<kii_mqtt_event_t, uint32_t>>({ { event, detail } });
    };

    std::string sent;
    mqtt_ctx.on_send = [&sent](void*, const char* buffer, size_t length, size_t* out_sent_length) {
        sent.append(buffer, length);
        *out_sent_length = length;
        return EBISU_SOCK_OK;
    };
    size_t served = 0;

    std::vector<std::string> pushed;
    khct::cb::PushCtx push_ctx;
    push_ctx.on_push = [&pushed](const kii_mqtt_message_t* message) {
        pushed.emplace_back(message->payload, message->payload_length);
    };
    kii_set_cb_mqtt_message(&kii, khct::cb::cb_push, &push_ctx);

    mqtt_state_t state;
    _init_mqtt_state(&kii, &state);
    auto reset = [&]() {
        events.clear();
        sent.clear();
        pushed.clear();
        served = 0;
    };
    // A message as it comes while the task waits, read to its end in the
    // same wait.
    auto receive = [&](const std::string& packet) {
        reset();
        serve_stream(mqtt_ctx, packet, served);
        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        _mqtt_state_recv_ready(&state);
    };
    // CONNECT on a new connection, and what comes for CONNACK.
    auto connect_with = [&](const std::string& packet) {
        _mqtt_state_reconnect(&state);
        reset();
        serve_stream(mqtt_ctx, packet, served);
        ready_to_connect(&state, mqtt_ctx);
        _mqtt_state_sock_connect(&state);
    };
    const std::string next = publish_packet("topic", "next");

    SECTION("a remaining length written longer than it takes") {
        const std::string lengths[] = {
            std::string("\x80\x00", 2),
            std::string("\x82\x00", 2),
            std::string("\x82\x80\x00", 3),
            std::string("\xff\xff\x80\x00", 4),
        };
        for (const std::string& length : lengths) {
            INFO("length " << (int)(unsigned char)length[0] << " " << length.size());
            receive("\x30" + length + next);
            CHECK( state.info.task_state == KII_MQTT_ST_RECONNECT );
            CHECK( pushed.empty() );
            CHECK( served == 1 + length.size() );
            CHECK( told(KII_MQTT_EVENT_RECV_FAILED, KII_MQTT_ST_RECV_READY) );

            connect_with("\x20" + length);
            CHECK( state.info.task_state == KII_MQTT_ST_RECONNECT );
            CHECK( told(KII_MQTT_EVENT_RECV_FAILED, KII_MQTT_ST_SOCK_CONNECT) );
        }
        // As short as it can be, in each number of bytes, it is taken.
        receive(publish_packet("t", std::string(125, 'x')));
        CHECK( pushed.size() == 1 );
        receive(publish_packet("t", std::string(126, 'x')));
        CHECK( pushed.size() == 1 );
    }

    SECTION("while waiting, any packet but PUBLISH and PINGRESP, or one with other flags") {
        for (int byte1 = 0; byte1 < 256; ++byte1) {
            if ((byte1 & 0xf0) == 0x30 || byte1 == 0xd0) {
                continue;
            }
            INFO("first byte " << byte1);
            receive(std::string(1, (char)byte1) + std::string("\x02\x00\x01", 3) + next);
            CHECK( state.info.task_state == KII_MQTT_ST_RECONNECT );
            CHECK( served == 2 );
            CHECK( pushed.empty() );
            CHECK( told(KII_MQTT_EVENT_UNEXPECTED_PACKET, byte1) );
        }
        receive(std::string("\xd0\x00", 2));
        CHECK( state.info.task_state == KII_MQTT_ST_RECV_READY );
        CHECK( events.empty() );
    }

    SECTION("CONNACK and SUBACK with flags") {
        for (int flags = 1; flags < 16; ++flags) {
            INFO("flags " << flags);
            connect_with(std::string(1, (char)(0x20 | flags)) + std::string("\x02\x00\x00", 3));
            CHECK( state.info.task_state == KII_MQTT_ST_RECONNECT );
            CHECK( told(KII_MQTT_EVENT_UNEXPECTED_PACKET, 0x20 | flags) );

            reset();
            serve_stream(mqtt_ctx, std::string(1, (char)(0x90 | flags)) + std::string("\x03\x00\x01\x00", 4), served);
            as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_SUBACK);
            _mqtt_state_recv_suback(&state);
            CHECK( state.info.task_state == KII_MQTT_ST_RECONNECT );
            CHECK( told(KII_MQTT_EVENT_UNEXPECTED_PACKET, 0x90 | flags) );
        }
    }

    SECTION("CONNACK's acknowledge flags") {
        // Each with whether the task asks for a clean session.
        const struct {
            const char* name;
            unsigned char flags;
            unsigned char return_code;
            bool clean_session;
            bool taken;
        } cases[] = {
            { "none", 0x00, 0x00, true, true },
            { "a reserved one", 0x02, 0x00, true, false },
            { "all", 0xff, 0x00, false, false },
            { "Session Present for a clean session", 0x01, 0x00, true, false },
            { "Session Present for a session kept", 0x01, 0x00, false, true },
            { "Session Present on a refusal", 0x01, 0x05, false, false },
        };
        for (const auto& c : cases) {
            INFO(c.name);
            kii_set_mqtt_clean_session(&kii, c.clean_session);
            connect_with(std::string("\x20\x02", 2) + (char)c.flags + (char)c.return_code);
            if (c.taken) {
                CHECK( state.info.task_state == KII_MQTT_ST_RECV_SUBACK );
                CHECK( told(KII_MQTT_EVENT_CONNACK, c.return_code) );
            } else {
                CHECK( state.info.task_state == KII_MQTT_ST_RECONNECT );
                CHECK( told(KII_MQTT_EVENT_UNEXPECTED_PACKET, 0x20) );
            }
        }
        // MQTT 3.1 has a byte there that it doesn't use.
        kii_set_mqtt_clean_session(&kii, true);
        kii_set_mqtt_version(&kii, KII_MQTT_VERSION_3_1);
        connect_with(std::string("\x20\x02\xff\x00", 4));
        CHECK( state.info.task_state == KII_MQTT_ST_RECV_SUBACK );
    }

    SECTION("SUBACK's return code, a QoS no higher than asked for, or a refusal") {
        for (kii_mqtt_qos_t asked : { KII_MQTT_QOS_0, KII_MQTT_QOS_1 }) {
            kii_set_mqtt_qos(&kii, asked);
            for (int code = 0; code < 256; ++code) {
                INFO("asked " << (int)asked << ", return code " << code);
                reset();
                serve_stream(mqtt_ctx, std::string("\x90\x03\x00\x01", 4) + (char)code, served);
                as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_SUBACK);
                _mqtt_state_recv_suback(&state);
                if (code <= (int)asked) {
                    CHECK( state.info.task_state == KII_MQTT_ST_RECV_READY );
                    CHECK( told(KII_MQTT_EVENT_SUBACK, code) );
                } else if (code == 0x80) {
                    CHECK( state.info.task_state == KII_MQTT_ST_RECONNECT );
                    CHECK( told(KII_MQTT_EVENT_SUBACK, 0x80) );
                } else {
                    CHECK( state.info.task_state == KII_MQTT_ST_RECONNECT );
                    CHECK( told(KII_MQTT_EVENT_UNEXPECTED_PACKET, 0x90) );
                }
            }
        }
    }

    SECTION("DUP at QoS 0") {
        std::string packet = publish_packet("topic", "{}");
        packet[0] = (char)0x38;
        receive(packet + next);
        CHECK( state.info.task_state == KII_MQTT_ST_RECONNECT );
        CHECK( pushed.empty() );
        CHECK( told(KII_MQTT_EVENT_UNEXPECTED_PACKET, 0x38) );
    }

    SECTION("a packet identifier of 0 at QoS 1") {
        for (size_t payload_size : { (size_t)2, sizeof(mqtt_buff) }) {
            INFO("payload of " << payload_size);
            const std::string packet = publish_qos1_packet("topic", 0, std::string(payload_size, 'x'));
            receive(packet + next);
            CHECK( state.info.task_state == KII_MQTT_ST_RECONNECT );
            CHECK( pushed.empty() );
            // Not acknowledged.
            CHECK( sent.empty() );
            CHECK( told(KII_MQTT_EVENT_MESSAGE_MALFORMED, packet.size() - (payload_size > 100 ? 3 : 2)) );
        }
        // Any other is taken, and acknowledged.
        receive(publish_qos1_packet("topic", 0xffff, "{}"));
        CHECK( pushed.size() == 1 );
        CHECK( sent == std::string("\x40\x02\xff\xff", 4) );
    }

    SECTION("an empty topic, in the buffer or too large for it") {
        for (size_t payload_size : { (size_t)2, sizeof(mqtt_buff) }) {
            INFO("payload of " << payload_size);
            receive(publish_packet("", std::string(payload_size, 'x')) + next);
            CHECK( state.info.task_state == KII_MQTT_ST_RECONNECT );
            CHECK( pushed.empty() );
            REQUIRE( events.size() == 1 );
            CHECK( events[0].first == KII_MQTT_EVENT_MESSAGE_MALFORMED );
        }
    }

    SECTION("a topic MQTT doesn't allow") {
        const std::string topics[] = {
            "a/+", "#", "a/#", std::string("a\0b", 3),
            // Overlong, a surrogate, past U+10FFFF, a lone continuation byte,
            // cut short, and bytes UTF-8 has none of.
            "\xc0\x80", "\xe0\x80\x80", "\xed\xa0\x80", "\xf4\x90\x80\x80", "\x80",
            "\xc3", "\xe2\x82", "\xf0\x9f\x98", "\xfe", "\xff",
        };
        for (const std::string& topic : topics) {
            INFO("topic " << topic.size() << " bytes, first " << (int)(unsigned char)topic[0]);
            receive(publish_qos1_packet(topic, 7, "{}") + next);
            CHECK( state.info.task_state == KII_MQTT_ST_RECONNECT );
            CHECK( pushed.empty() );
            CHECK( sent.empty() );
        }
    }

    SECTION("a topic in UTF-8 is taken") {
        const std::string topics[] = {
            "a", "a/b", "\x7f", "\xc2\x80", "\xc3\xa9", "\xdf\xbf", "\xe0\xa0\x80",
            "\xe2\x82\xac", "\xed\x9f\xbf", "\xee\x80\x80", "\xef\xbf\xbf",
            "\xf0\x90\x80\x80", "\xf0\x9f\x98\x80", "\xf4\x8f\xbf\xbf",
        };
        for (const std::string& topic : topics) {
            INFO("topic " << topic.size() << " bytes, first " << (int)(unsigned char)topic[0]);
            receive(publish_packet(topic, "{}"));
            CHECK( state.info.task_state == KII_MQTT_ST_RECV_READY );
            CHECK( pushed == std::vector<std::string>({ "{}" }) );
        }
    }

    // Every topic of 1 and 2 bytes, and those of 3 and 4 that start as a
    // character of that length does, against the table. Each as it's made,
    // for a board without the memory for all of them at once, some 180000.
    SECTION("topics, byte by byte") {
        size_t tried = 0;
        size_t taken = 0;
        auto check = [&](const std::string& topic) {
            receive(publish_packet(topic, "{}"));
            const bool expected = is_publish_topic(topic);
            if ((state.info.task_state == KII_MQTT_ST_RECV_READY) != expected) {
                INFO("topic of " << topic.size() << " bytes: " << (int)(unsigned char)topic[0] <<
                        " " << (topic.size() > 1 ? (int)(unsigned char)topic[1] : -1) <<
                        " " << (topic.size() > 2 ? (int)(unsigned char)topic[2] : -1) <<
                        " " << (topic.size() > 3 ? (int)(unsigned char)topic[3] : -1));
                CHECK( expected == !expected );
            }
            ++tried;
            taken += expected ? 1 : 0;
        };
        for (int a = 0; a < 256; ++a) {
            check(std::string(1, (char)a));
            for (int b = 0; b < 256; ++b) {
                check(std::string(1, (char)a) + (char)b);
            }
        }
        for (int a = 0xe0; a < 0x100; ++a) {
            for (int b = 0; b < 256; ++b) {
                for (int c : { 0x00, 0x41, 0x7f, 0x80, 0xbf, 0xc0, 0xff }) {
                    check(std::string(1, (char)a) + (char)b + (char)c);
                    if (a >= 0xf0) {
                        check(std::string(1, (char)a) + (char)b + (char)c + '\x80');
                        check(std::string(1, (char)a) + (char)b + (char)c + '\xc0');
                    }
                }
            }
        }
        CHECK( taken > 0 );
        CHECK( taken < tried );
    }
}

// The callback got the payload alone: neither the topic, nor the flags, nor the
// packet identifier reached the application.
TEST_CASE( "The message callback gets what the PUBLISH carried" ) {
    char mqtt_buff[64];
    kii_t kii;
    kii_init(&kii);
    khct::cb::MqttCtx mqtt_ctx;
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    mqtt_ctx.set_buff(mqtt_buff, sizeof(mqtt_buff));
    kii_set_system(&kii, khct::cb::delay_only_system());
    mqtt_ctx.set_system(khct::cb::delay_only_system());
    kii._keep_alive_interval = 300;
    // A receive timeout below the keep-alive, which kmqtt needs to connect.
    mqtt_ctx.set_to_recv(15);

    std::string sent;
    mqtt_ctx.on_send = [&sent](void*, const char* buffer, size_t length, size_t* out_sent_length) {
        sent.append(buffer, length);
        *out_sent_length = length;
        return EBISU_SOCK_OK;
    };
    size_t served = 0;

    // What the callback got, copied, as it is good only until the callback
    // returns, with where its pointers pointed as offsets into the buffer.
    struct Got {
        std::string topic;
        size_t topic_length;
        bool topic_terminated;
        long topic_at;
        std::string payload;
        long payload_at;
        kii_mqtt_qos_t qos;
        bool retain;
        bool dup;
        uint16_t packet_id;
    };
    std::vector<Got> got;
    khct::cb::PushCtx push_ctx;
    push_ctx.on_push = [&got, &mqtt_buff](const kii_mqtt_message_t* message) {
        got.push_back({
            std::string(message->topic, message->topic_length),
            message->topic_length,
            message->topic[message->topic_length] == '\0',
            (long)(message->topic - mqtt_buff),
            std::string(message->payload, message->payload_length),
            (long)(message->payload - mqtt_buff),
            message->qos,
            message->retain,
            message->dup,
            message->packet_id });
    };
    kii_set_cb_mqtt_message(&kii, khct::cb::cb_push, &push_ctx);

    mqtt_state_t state;
    _init_mqtt_state(&kii, &state);
    // A message as it comes while the task waits, read to its end, or while it
    // subscribes, before SUBACK, which the same step reads after it.
    auto receive = [&](const std::string& packet, kii_mqtt_task_state_t waiting) {
        got.clear();
        sent.clear();
        served = 0;
        const std::string stream = waiting == KII_MQTT_ST_RECV_SUBACK ? packet + suback_qos0 : packet;
        serve_stream(mqtt_ctx, stream, served);
        as_connected(&state, mqtt_ctx, waiting);
        if (waiting == KII_MQTT_ST_RECV_SUBACK) {
            _mqtt_state_recv_suback(&state);
        } else {
            _mqtt_state_recv_ready(&state);
        }
        CHECK( state.info.task_state == KII_MQTT_ST_RECV_READY );
        CHECK( served == stream.length() );
        REQUIRE( got.size() == 1 );
        return got[0];
    };
    const kii_mqtt_task_state_t ready = KII_MQTT_ST_RECV_READY;

    SECTION("at QoS 0") {
        Got g = receive(publish_packet("devices/1", "{\"a\":1}"), ready);
        CHECK( g.topic == "devices/1" );
        CHECK( g.topic_length == 9 );
        CHECK( g.topic_terminated );
        CHECK( g.topic_at == 0 );
        CHECK( g.payload == "{\"a\":1}" );
        CHECK( g.payload_at == 2 + 9 );
        CHECK( g.qos == KII_MQTT_QOS_0 );
        CHECK( g.retain == false );
        CHECK( g.dup == false );
        CHECK( g.packet_id == 0 );
        CHECK( sent.empty() );
    }

    SECTION("at QoS 1") {
        Got g = receive(publish_qos1_packet("devices/1", 0x1234, "{}"), ready);
        CHECK( g.topic == "devices/1" );
        CHECK( g.topic_terminated );
        CHECK( g.payload == "{}" );
        CHECK( g.payload_at == 2 + 9 + 2 );
        CHECK( g.qos == KII_MQTT_QOS_1 );
        CHECK( g.retain == false );
        CHECK( g.dup == false );
        CHECK( g.packet_id == 0x1234 );
        CHECK( sent == std::string("\x40\x02\x12\x34", 4) );
    }

    SECTION("retained, sent again, or both") {
        std::string packet = publish_packet("t", "p");
        packet[0] = 0x31;
        Got g = receive(packet, ready);
        CHECK( g.qos == KII_MQTT_QOS_0 );
        CHECK( g.retain );
        CHECK( g.dup == false );

        g = receive(publish_qos1_packet("t", 7, "p", 0x33), ready);
        CHECK( g.qos == KII_MQTT_QOS_1 );
        CHECK( g.retain );
        CHECK( g.dup == false );

        g = receive(publish_qos1_packet("t", 7, "p", 0x3a), ready);
        CHECK( g.retain == false );
        CHECK( g.dup );
        CHECK( g.packet_id == 7 );

        g = receive(publish_qos1_packet("t", 7, "p", 0x3b), ready);
        CHECK( g.retain );
        CHECK( g.dup );
    }

    SECTION("before SUBACK") {
        Got g = receive(publish_qos1_packet("t", 9, "p", 0x33), KII_MQTT_ST_RECV_SUBACK);
        CHECK( g.topic == "t" );
        CHECK( g.topic_terminated );
        CHECK( g.payload == "p" );
        CHECK( g.qos == KII_MQTT_QOS_1 );
        CHECK( g.retain );
        CHECK( g.dup == false );
        CHECK( g.packet_id == 9 );

        g = receive(publish_qos1_packet("t", 9, "p", 0x3a), KII_MQTT_ST_RECV_SUBACK);
        CHECK( g.retain == false );
        CHECK( g.dup );

        g = receive(publish_packet("t", "p"), KII_MQTT_ST_RECV_SUBACK);
        CHECK( g.qos == KII_MQTT_QOS_0 );
        CHECK( g.retain == false );
        CHECK( g.dup == false );
        CHECK( g.packet_id == 0 );
    }

    // Terminated where its length was, and as far into the buffer as it goes.
    SECTION("topics as short and as long as the buffer has room for") {
        Got g = receive(publish_packet("t", ""), ready);
        CHECK( g.topic == "t" );
        CHECK( g.topic_terminated );
        CHECK( g.payload.empty() );
        CHECK( g.payload_at == 3 );

        const std::string longest(sizeof(mqtt_buff) - 2, 'x');
        g = receive(publish_packet(longest, ""), ready);
        CHECK( g.topic == longest );
        CHECK( g.topic_terminated );
        CHECK( g.payload.empty() );
        CHECK( g.payload_at == (long)sizeof(mqtt_buff) );

        const std::string with_id(sizeof(mqtt_buff) - 4, 'y');
        g = receive(publish_qos1_packet(with_id, 1, ""), ready);
        CHECK( g.topic == with_id );
        CHECK( g.topic_terminated );
        CHECK( g.packet_id == 1 );
        CHECK( g.payload_at == (long)sizeof(mqtt_buff) );
    }

    SECTION("a payload of any byte, with the topic's bytes in it") {
        const std::string payload("\x00\x05topic\xff", 8);
        Got g = receive(publish_packet("topic", payload), ready);
        CHECK( g.topic == "topic" );
        CHECK( g.topic_terminated );
        CHECK( g.payload == payload );
    }
}

// kii_mqtt_publish() waits for the task, which runs in a task of its own. Here
// the task runs one state in each of the call's waits, as it would beside it,
// and none in its own waits. The broker reads what the task sends, and the task
// reads to_task: each string as it comes, an empty one as the broker closing
// the connection, and with none left, a receive that times out.
TEST_CASE( "kii_mqtt_publish() has the task publish, one message at a time" ) {
    char mqtt_buff[256];
    kii_t kii;
    kii_init(&kii);
    khct::cb::MqttCtx mqtt_ctx;
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    mqtt_ctx.set_buff(mqtt_buff, sizeof(mqtt_buff));
    strcpy(kii._author.author_id, "th.1");
    khct::cb::PushCtx push_ctx;
    std::vector<std::string> pushed;
    push_ctx.on_push = [&pushed](const kii_mqtt_message_t* message) {
        pushed.push_back(std::string(message->payload, message->payload_length));
    };
    kii_set_cb_mqtt_message(&kii, khct::cb::cb_push, &push_ctx);
    std::vector<std::pair<kii_mqtt_event_t, uint32_t>> events;
    kii_set_cb_mqtt_event(&kii, [](kii_mqtt_event_t event, uint32_t detail, void* userdata) {
        ((std::vector<std::pair<kii_mqtt_event_t, uint32_t>>*)userdata)->push_back(
                std::make_pair(event, detail));
    }, &events);

    // Held only around what the call and the task share: never twice, nor over
    // a socket operation.
    int held = 0;
    khct::cb::LockCtx lock;
    lock.on_lock = [&held]() { CHECK( held == 0 ); ++held; };
    lock.on_unlock = [&held]() { CHECK( held == 1 ); --held; };
    kii_set_mqtt_lock(&kii, lock.get());

    mqtt_state_t state;
    bool task_runs = true;
    bool in_task = false;
    // Run in place of the next state, once.
    std::function<void()> instead_of_state;
    // Waits of the call's in which the task, busy elsewhere, runs no state.
    int skipped_states = 0;
    uint64_t now_ms = 0;
    int task_waits_of_a_second = 0;
    int task_waits_of_a_turn = 0;
    // Set, a call still waiting after this many waits of its own with no task
    // running is let go, with a result no path gives, rather than wait for
    // good.
    int waits_before_letting_go = 0;
    khct::cb::SystemCtx sys;
    sys.on_task_create = [](const char*, EBISU_TASK_ENTRY, void*) { return EBISU_TASK_OK; };
    sys.on_monotonic_ms = [&now_ms]() { return now_ms; };
    sys.on_delay_ms = [&](uint32_t ms) {
        now_ms += ms;
        if (in_task) {
            task_waits_of_a_second += ms == 1000 ? 1 : 0;
            task_waits_of_a_turn += ms == KII_MQTT_RECV_WAIT_TURN_MS ? 1 : 0;
            return;
        }
        if (!task_runs || state.info.task_state >= KII_MQTT_ST_ERR_EXIT) {
            if (waits_before_letting_go > 0 && --waits_before_letting_go == 0) {
                kii._mqtt_pub_result = KII_ERR_PARSE_JSON;
                kii._mqtt_pub_state = KII_MQTT_PUB_DONE;
            }
            return;
        }
        if (skipped_states > 0) {
            --skipped_states;
            return;
        }
        in_task = true;
        if (instead_of_state) {
            std::function<void()> f = instead_of_state;
            instead_of_state = nullptr;
            f();
        } else {
            mqtt_state_handlers[state.info.task_state](&state);
        }
        in_task = false;
    };
    kii_set_system(&kii, sys.system());
    mqtt_ctx.set_system(sys.system());

    std::string sent;
    int sends = 0;
    // Whether each send that starts a PUBLISH fails, in turn, until there are
    // none left.
    std::deque<bool> publish_send_fails;
    mqtt_ctx.on_connect = [](void*, const char*, uint16_t) { return EBISU_SOCK_OK; };
    mqtt_ctx.on_send = [&](void*, const char* buffer, size_t length, size_t* out_sent_length) {
        CHECK( held == 0 );
        if (length > 0 && ((unsigned char)buffer[0] & 0xf0) == 0x30 &&
                !publish_send_fails.empty()) {
            const bool fail = publish_send_fails.front();
            publish_send_fails.pop_front();
            if (fail) {
                return EBISU_SOCK_FAIL;
            }
        }
        ++sends;
        sent.append(buffer, length);
        *out_sent_length = length;
        return EBISU_SOCK_OK;
    };
    std::deque<std::string> to_task;
    mqtt_ctx.on_recv = [&](void*, char* buffer, size_t length_to_read, size_t* out_actual_length) {
        CHECK( held == 0 );
        if (to_task.empty()) {
            return EBISU_SOCK_FAIL;
        }
        std::string& next = to_task.front();
        *out_actual_length = next.copy(buffer, length_to_read);
        next.erase(0, *out_actual_length);
        if (next.empty()) {
            to_task.pop_front();
        }
        return EBISU_SOCK_OK;
    };
    mqtt_ctx.on_close = [](void*) { return EBISU_SOCK_OK; };

    kii_mqtt_endpoint_t endpoint;
    memset(&endpoint, 0, sizeof(endpoint));
    strcpy(endpoint.host, "broker.example.com");
    strcpy(endpoint.topic, "devices/1/in");
    strcpy(endpoint.username, "user");
    strcpy(endpoint.password, "pass");
    endpoint.port_ssl = 8883;
    // Without a keep-alive, so that no PINGREQ comes between.
    REQUIRE( kii_start_mqtt_task_with_endpoint(&kii, &endpoint, 0) == KII_ERR_OK );
    _init_mqtt_state(&kii, &state);
    // Connected and subscribed.
    as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);

    const std::string connack("\x20\x02\x00\x00", 4);
    const std::string suback("\x90\x03\x00\x01\x00", 5);
    auto puback = [](uint16_t id) {
        return std::string("\x40\x02", 2) + (char)(id >> 8) + (char)(id & 0xff);
    };
    auto ends_with = [](const std::string& s, const std::string& end) {
        return s.size() >= end.size() && s.compare(s.size() - end.size(), end.size(), end) == 0;
    };
    auto subscribe_sent = [&sent]() {
        return sent.find(std::string("\x82\x11\x00\x01\x00\x0c" "devices/1/in", 18)) != std::string::npos;
    };

    SECTION("at QoS 0, done once sent") {
        CHECK( kii_mqtt_publish(&kii, "devices/1/out", "{\"a\":1}", 7, KII_MQTT_QOS_0, false, 1000) == KII_ERR_OK );
        CHECK( sent == publish_packet("devices/1/out", "{\"a\":1}") );
        CHECK( sends == 1 );
        CHECK( state.info.task_state == KII_MQTT_ST_RECV_READY );
        CHECK( kii._mqtt_pub_state == KII_MQTT_PUB_FREE );
        // The caller's, which the task no longer has.
        CHECK( kii._mqtt_pub.topic == nullptr );
        CHECK( kii._mqtt_pub.payload == nullptr );
        CHECK( events.empty() );

        sent.clear();
        CHECK( kii_mqtt_publish(&kii, "devices/1/out", NULL, 0, KII_MQTT_QOS_0, true, 1000) == KII_ERR_OK );
        std::string retained = publish_packet("devices/1/out", "");
        retained[0] = 0x31;
        CHECK( sent == retained );
    }

    SECTION("at QoS 1, done once acknowledged, each with an identifier of its own") {
        to_task.push_back(puback(2));
        CHECK( kii_mqtt_publish(&kii, "devices/1/out", "one", 3, KII_MQTT_QOS_1, false, 1000) == KII_ERR_OK );
        CHECK( sent == publish_qos1_packet("devices/1/out", 2, "one") );
        CHECK( to_task.empty() );
        CHECK( kii._mqtt_pub_state == KII_MQTT_PUB_FREE );

        sent.clear();
        to_task.push_back(puback(3));
        CHECK( kii_mqtt_publish(&kii, "devices/1/out", "two", 3, KII_MQTT_QOS_1, true, 1000) == KII_ERR_OK );
        CHECK( sent == publish_qos1_packet("devices/1/out", 3, "two", 0x33) );
        CHECK( events.empty() );
        CHECK( state.info.task_state == KII_MQTT_ST_RECV_READY );
    }

    SECTION("identifiers go round from 2, skipping 0 and SUBSCRIBE's 1") {
        mqtt_ctx.kmqtt._last_id = 65534;
        to_task.push_back(puback(65535));
        CHECK( kii_mqtt_publish(&kii, "t", "", 0, KII_MQTT_QOS_1, false, 1000) == KII_ERR_OK );
        to_task.push_back(puback(2));
        CHECK( kii_mqtt_publish(&kii, "t", "", 0, KII_MQTT_QOS_1, false, 1000) == KII_ERR_OK );
        CHECK( sent == publish_qos1_packet("t", 65535, "") + publish_qos1_packet("t", 2, "") );
    }

    SECTION("messages that come while it awaits a PUBACK still reach the message callback") {
        to_task.push_back(publish_packet("devices/1/in", "first") + publish_packet("devices/1/in", "second"));
        to_task.push_back(puback(2));
        CHECK( kii_mqtt_publish(&kii, "devices/1/out", "x", 1, KII_MQTT_QOS_1, false, 1000) == KII_ERR_OK );
        CHECK( pushed == std::vector<std::string>({ "first", "second" }) );
    }

    SECTION("at QoS 1, sent again with DUP on the next connection, until acknowledged") {
        // The broker closes the connection before acknowledging it.
        to_task.push_back("");
        to_task.push_back(connack);
        to_task.push_back(suback);
        to_task.push_back(puback(2));
        CHECK( kii_mqtt_publish(&kii, "devices/1/out", "x", 1, KII_MQTT_QOS_1, false, 60000) == KII_ERR_OK );
        const std::string first = publish_qos1_packet("devices/1/out", 2, "x");
        const std::string again = publish_qos1_packet("devices/1/out", 2, "x", 0x3a);
        CHECK( sent.compare(0, first.size(), first) == 0 );
        // After CONNECT and SUBSCRIBE, sent again.
        CHECK( subscribe_sent() );
        CHECK( sent.size() > first.size() + again.size() );
        CHECK( ends_with(sent, again) );
        CHECK( std::count(events.begin(), events.end(),
                    std::make_pair(KII_MQTT_EVENT_CLOSED_BY_BROKER, (uint32_t)0)) == 1 );
    }

    SECTION("a PUBACK of another message ends the connection, and the message is sent again") {
        to_task.push_back(puback(9));
        to_task.push_back(connack);
        to_task.push_back(suback);
        to_task.push_back(puback(2));
        CHECK( kii_mqtt_publish(&kii, "t", "x", 1, KII_MQTT_QOS_1, false, 60000) == KII_ERR_OK );
        CHECK( events.front() == std::make_pair(KII_MQTT_EVENT_UNEXPECTED_PACKET, (uint32_t)0x40) );
        CHECK( ends_with(sent, publish_qos1_packet("t", 2, "x", 0x3a)) );
    }

    SECTION("a send that fails at QoS 0 fails it, and the task reconnects") {
        publish_send_fails.push_back(true);
        CHECK( kii_mqtt_publish(&kii, "t", "x", 1, KII_MQTT_QOS_0, false, 1000) == KII_ERR_SOCK_SEND );
        CHECK( sent.empty() );
        CHECK( state.info.task_state == KII_MQTT_ST_RECONNECT );
        CHECK( events == std::vector<std::pair<kii_mqtt_event_t, uint32_t>>({
                    std::make_pair(KII_MQTT_EVENT_SEND_FAILED, (uint32_t)KII_MQTT_ST_SEND_PUBLISH) }) );
        CHECK( kii._mqtt_pub_state == KII_MQTT_PUB_FREE );
    }

    SECTION("a send that fails at QoS 1 is tried again with DUP on the next connection") {
        publish_send_fails.push_back(true);
        to_task.push_back(connack);
        to_task.push_back(suback);
        to_task.push_back(puback(2));
        CHECK( kii_mqtt_publish(&kii, "t", "x", 1, KII_MQTT_QOS_1, false, 60000) == KII_ERR_OK );
        CHECK( subscribe_sent() );
        CHECK( ends_with(sent, publish_qos1_packet("t", 2, "x", 0x3a)) );
        CHECK( events.front() == std::make_pair(KII_MQTT_EVENT_SEND_FAILED, (uint32_t)KII_MQTT_ST_SEND_PUBLISH) );
    }

    SECTION("larger than the MQTT buffer, sent a buffer's worth at a time") {
        const std::string payload(1000, 'p');
        CHECK( kii_mqtt_publish(&kii, "devices/1/out", payload.data(), payload.size(), KII_MQTT_QOS_0, false, 1000) == KII_ERR_OK );
        const std::string packet = publish_packet("devices/1/out", payload);
        CHECK( sent == packet );
        CHECK( sends == (int)((packet.size() + sizeof(mqtt_buff) - 1) / sizeof(mqtt_buff)) );
    }

    SECTION("a topic as long as MQTT allows") {
        const std::string topic(65535, 't');
        CHECK( kii_mqtt_publish(&kii, topic.c_str(), "x", 1, KII_MQTT_QOS_0, false, 1000) == KII_ERR_OK );
        CHECK( sent == publish_packet(topic, "x") );
    }

    SECTION("the same with MQTT 3.1") {
        kii_set_mqtt_version(&kii, KII_MQTT_VERSION_3_1);
        to_task.push_back(puback(2));
        CHECK( kii_mqtt_publish(&kii, "t", "x", 1, KII_MQTT_QOS_1, false, 1000) == KII_ERR_OK );
        CHECK( sent == publish_qos1_packet("t", 2, "x") );
    }

    SECTION("a message the task hasn't sent by the timeout isn't sent") {
        task_runs = false;
        CHECK( kii_mqtt_publish(&kii, "t", "x", 1, KII_MQTT_QOS_0, false, 500) == KII_ERR_TIMEOUT );
        CHECK( now_ms >= 500 );
        CHECK( now_ms < 600 );
        CHECK( kii._mqtt_pub_state == KII_MQTT_PUB_FREE );
        task_runs = true;
        for (int i = 0; i < 5; ++i) {
            mqtt_state_handlers[state.info.task_state](&state);
        }
        CHECK( sent.empty() );
    }

    SECTION("a timeout of 0 waits for nothing") {
        CHECK( kii_mqtt_publish(&kii, "t", "x", 1, KII_MQTT_QOS_0, false, 0) == KII_ERR_TIMEOUT );
        CHECK( sent.empty() );
        CHECK( now_ms == 0 );
    }

    SECTION("timed out without a monotonic clock, by its waits") {
        sys.ops.monotonic_ms = NULL;
        task_runs = false;
        CHECK( kii_mqtt_publish(&kii, "t", "x", 1, KII_MQTT_QOS_0, false, 500) == KII_ERR_TIMEOUT );
        CHECK( now_ms >= 500 );
        CHECK( now_ms < 600 );
    }

    SECTION("a send under way when the timeout runs out is waited for, as it reads the message") {
        // The task takes the message, then is slower to send it than the call
        // waits.
        instead_of_state = [&]() {
            _mqtt_state_recv_ready(&state);
            CHECK( state.info.task_state == KII_MQTT_ST_SEND_PUBLISH );
            skipped_states = 50;
        };
        CHECK( kii_mqtt_publish(&kii, "t", "x", 1, KII_MQTT_QOS_0, false, 100) == KII_ERR_OK );
        CHECK( now_ms > 500 );
        CHECK( sent == publish_packet("t", "x") );
    }

    // The next message waited for that PUBACK, or for the next connection: a
    // broker that never acknowledged one message kept every one after it
    // from being sent for as long as the connection lasted.
    SECTION("timed out awaiting its PUBACK, it is done with, and the next doesn't wait for it") {
        khct::cb::LoggerCtx log;
        kii_set_logger(&kii, log.get());
        auto logged = [&log](ebisu_log_level_t level, const std::string& text) {
#ifdef EBISU_NO_LOG
            (void)level;
            (void)text;
            return log.lines.empty();
#else
            for (const auto& line : log.lines) {
                if (line.first == level && line.second.find(text) != std::string::npos) {
                    return true;
                }
            }
            return false;
#endif
        };
        // The task's states, a few at most, with no call waiting on it.
        auto run_task_until = [&](const std::function<bool()>& done) {
            in_task = true;
            for (int i = 0; i < 20 && !done(); ++i) {
                mqtt_state_handlers[state.info.task_state](&state);
            }
            in_task = false;
        };
        CHECK( kii_mqtt_publish(&kii, "t", "x", 1, KII_MQTT_QOS_1, false, 500) == KII_ERR_TIMEOUT );
        CHECK( sent == publish_qos1_packet("t", 2, "x") );
        CHECK( kii._mqtt_pub_state == KII_MQTT_PUB_FREE );
        CHECK( mqtt_ctx.kmqtt._unacked_first == 2 );
        CHECK( kii._mqtt_pub.topic == nullptr );
        CHECK( kii._mqtt_pub.payload == nullptr );
        CHECK( logged(EBISU_LOG_WARNING, "no PUBACK of message 2 within 500 ms") );
        sent.clear();

        SECTION("the next is sent at once") {
            CHECK( kii_mqtt_publish(&kii, "t", "y", 1, KII_MQTT_QOS_0, false, 500) == KII_ERR_OK );
            CHECK( sent == publish_packet("t", "y") );
            CHECK( events.empty() );
        }

        SECTION("its PUBACK, coming late, is no surprise, and is logged") {
            to_task.push_back(puback(2));
            CHECK( kii_mqtt_publish(&kii, "t", "y", 1, KII_MQTT_QOS_0, false, 500) == KII_ERR_OK );
            CHECK( sent == publish_packet("t", "y") );
            // Read by the task, in a turn of its own.
            run_task_until([&] { return to_task.empty(); });
            CHECK( to_task.empty() );
            CHECK( events.empty() );
            CHECK( state.info.task_state == KII_MQTT_ST_RECV_READY );
            CHECK( logged(EBISU_LOG_INFO, "the PUBACK of message 2 came after") );
        }

        SECTION("nor is it one while the next awaits its own") {
            to_task.push_back(puback(2));
            to_task.push_back(puback(3));
            CHECK( kii_mqtt_publish(&kii, "t", "z", 1, KII_MQTT_QOS_1, false, 60000) == KII_ERR_OK );
            CHECK( sent == publish_qos1_packet("t", 3, "z") );
            CHECK( events.empty() );
            CHECK( kii._mqtt_pub_state == KII_MQTT_PUB_FREE );
        }

        SECTION("nor does it end the next's wait for its own") {
            to_task.push_back(puback(2));
            CHECK( kii_mqtt_publish(&kii, "t", "z", 1, KII_MQTT_QOS_1, false, 500) == KII_ERR_TIMEOUT );
            CHECK( sent == publish_qos1_packet("t", 3, "z") );
            CHECK( to_task.empty() );
            CHECK( events.empty() );
        }

        SECTION("several in a row leave the first to tell from") {
            CHECK( kii_mqtt_publish(&kii, "t", "z", 1, KII_MQTT_QOS_1, false, 500) == KII_ERR_TIMEOUT );
            CHECK( mqtt_ctx.kmqtt._unacked_first == 2 );
            CHECK( mqtt_ctx.kmqtt._unacked_last == 3 );
            to_task.push_back(puback(3));
            to_task.push_back(puback(2));
            to_task.push_back(puback(4));
            sent.clear();
            CHECK( kii_mqtt_publish(&kii, "t", "w", 1, KII_MQTT_QOS_1, false, 60000) == KII_ERR_OK );
            CHECK( sent == publish_qos1_packet("t", 4, "w") );
            CHECK( events.empty() );
        }

        SECTION("a PUBACK of no message given is still a surprise") {
            to_task.push_back(puback(9));
            to_task.push_back(connack);
            to_task.push_back(suback);
            to_task.push_back(puback(3));
            CHECK( kii_mqtt_publish(&kii, "t", "z", 1, KII_MQTT_QOS_1, false, 60000) == KII_ERR_OK );
            CHECK( events.front() == std::make_pair(KII_MQTT_EVENT_UNEXPECTED_PACKET, (uint32_t)0x40) );
        }

        SECTION("a new connection forgets it, and the message isn't sent again") {
            to_task.push_back("");
            to_task.push_back(connack);
            to_task.push_back(suback);
            run_task_until([&] {
                return to_task.empty() && state.info.task_state == KII_MQTT_ST_RECV_READY;
            });
            REQUIRE( to_task.empty() );
            CHECK( subscribe_sent() );
            CHECK( sent.find(publish_qos1_packet("t", 2, "x", 0x3a)) == std::string::npos );
            CHECK( mqtt_ctx.kmqtt._unacked_first == 0 );
            CHECK( kii_mqtt_publish(&kii, "t", "y", 1, KII_MQTT_QOS_0, false, 500) == KII_ERR_OK );
            CHECK( ends_with(sent, publish_packet("t", "y")) );
            // Its PUBACK on this one would be of nothing sent on it.
            events.clear();
            to_task.push_back(puback(2));
            run_task_until([&] { return !events.empty(); });
            REQUIRE_FALSE( events.empty() );
            CHECK( events.front() == std::make_pair(KII_MQTT_EVENT_UNEXPECTED_PACKET, (uint32_t)0x40) );
        }
    }

    SECTION("a late PUBACK is told from the identifiers given, round from 65535 to 2") {
        mqtt_ctx.kmqtt._last_id = 65533;
        CHECK( kii_mqtt_publish(&kii, "t", "a", 1, KII_MQTT_QOS_1, false, 500) == KII_ERR_TIMEOUT );
        CHECK( kii_mqtt_publish(&kii, "t", "b", 1, KII_MQTT_QOS_1, false, 500) == KII_ERR_TIMEOUT );
        CHECK( mqtt_ctx.kmqtt._unacked_first == 65534 );
        CHECK( mqtt_ctx.kmqtt._unacked_last == 65535 );
        // Both late ones, then its own.
        to_task.push_back(puback(65535));
        to_task.push_back(puback(65534));
        to_task.push_back(puback(2));
        sent.clear();
        CHECK( kii_mqtt_publish(&kii, "t", "c", 1, KII_MQTT_QOS_1, false, 60000) == KII_ERR_OK );
        CHECK( sent == publish_qos1_packet("t", 2, "c") );
        CHECK( events.empty() );
        // One not given yet, and the two MQTT and SUBSCRIBE keep, are none of them.
        CHECK( mqtt_ctx.kmqtt._unacked_last == 2 );
        for (uint16_t id : { (uint16_t)3, (uint16_t)0, (uint16_t)1, (uint16_t)65533 }) {
            CAPTURE( id );
            events.clear();
            // On the connection they were given on, still: the last refusal
            // ended it.
            as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
            mqtt_ctx.kmqtt._unacked_first = 65534;
            mqtt_ctx.kmqtt._unacked_last = 2;
            to_task.clear();
            to_task.push_back(puback(id));
            in_task = true;
            mqtt_state_handlers[state.info.task_state](&state);
            in_task = false;
            REQUIRE_FALSE( events.empty() );
            CHECK( events.front() == std::make_pair(KII_MQTT_EVENT_UNEXPECTED_PACKET, (uint32_t)0x40) );
        }
    }

    // The wait after a receive that timed out is the client's, which knows
    // nothing of messages given meanwhile, and lasts no longer than the turn
    // the task asks it to wait: a message given while the task receives is
    // sent a turn after the receive, not a second.
    SECTION("a message given while the task receives is sent a turn after it") {
        int receives = 0;
        mqtt_ctx.on_recv = [&](void*, char*, size_t, size_t*) {
            if (receives++ == 0) {
                kii._mqtt_pub_state = KII_MQTT_PUB_QUEUED;
            }
            return EBISU_SOCK_FAIL;
        };
        kii._mqtt_pub.topic = "t";
        kii._mqtt_pub.topic_length = 1;
        kii._mqtt_pub.payload = "x";
        kii._mqtt_pub.payload_length = 1;
        kii._mqtt_pub.qos = KII_MQTT_QOS_0;
        in_task = true;
        _mqtt_state_recv_ready(&state);
        in_task = false;
        CHECK( task_waits_of_a_second == 0 );
        CHECK( task_waits_of_a_turn == 1 );
        CHECK( state.info.task_state == KII_MQTT_ST_RECV_READY );
        _mqtt_state_recv_ready(&state);
        CHECK( state.info.task_state == KII_MQTT_ST_SEND_PUBLISH );
        CHECK( receives == 1 );
        _mqtt_state_send_publish(&state);
        CHECK( sent == publish_packet("t", "x") );
        CHECK( kii._mqtt_pub_state == KII_MQTT_PUB_DONE );
    }

    SECTION("a message not done when the task ends fails, and so does any call after") {
        kii_set_cb_task_continue(&kii, [](void*, void*) { return false; }, NULL);
        instead_of_state = [&kii]() { mqtt_start_task(&kii); };
        CHECK( kii_mqtt_publish(&kii, "t", "x", 1, KII_MQTT_QOS_1, false, 1000) == KII_ERR_FAIL );
        CHECK( kii._mqtt_pub_state == KII_MQTT_PUB_FREE );
        CHECK( kii._push_task_running == false );
        CHECK( kii_mqtt_publish(&kii, "t", "x", 1, KII_MQTT_QOS_0, false, 1000) == KII_ERR_FAIL );
        CHECK( now_ms < 50 );
        CHECK( sent.empty() );
    }

    // Taken, the message waited past the timeout to be sent, as a send under
    // way reads it. The task ending left it so, and the call waited for good.
    SECTION("a message taken when the task ends, before it is sent, fails too") {
        waits_before_letting_go = 100000;
        instead_of_state = [&]() {
            // Takes it, to send it next.
            _mqtt_state_recv_ready(&state);
            REQUIRE( state.info.task_state == KII_MQTT_ST_SEND_PUBLISH );
            REQUIRE( kii._mqtt_pub_state == KII_MQTT_PUB_SENDING );
            instead_of_state = [&]() {
                kii_set_cb_task_continue(&kii, [](void*, void*) { return false; }, NULL);
                mqtt_start_task(&kii);
                task_runs = false;
            };
        };
        CHECK( kii_mqtt_publish(&kii, "t", "x", 1, KII_MQTT_QOS_0, false, 1000) == KII_ERR_FAIL );
        CHECK( kii._mqtt_pub_state == KII_MQTT_PUB_FREE );
        CHECK( kii._push_task_running == false );
        CHECK( now_ms < 50 );
        CHECK( sent.empty() );
    }

    SECTION("refuses, sending nothing, what it can't publish") {
        task_runs = false;
        CHECK( kii_mqtt_publish(&kii, "", "x", 1, KII_MQTT_QOS_0, false, 1000) == KII_ERR_FAIL );
        CHECK( kii_mqtt_publish(&kii, NULL, "x", 1, KII_MQTT_QOS_0, false, 1000) == KII_ERR_FAIL );
        CHECK( kii_mqtt_publish(&kii, "a/+/b", "x", 1, KII_MQTT_QOS_0, false, 1000) == KII_ERR_FAIL );
        CHECK( kii_mqtt_publish(&kii, "a/#", "x", 1, KII_MQTT_QOS_0, false, 1000) == KII_ERR_FAIL );
        CHECK( kii_mqtt_publish(&kii, "a\xff", "x", 1, KII_MQTT_QOS_0, false, 1000) == KII_ERR_FAIL );
        CHECK( kii_mqtt_publish(&kii, "a\xc0\x80", "x", 1, KII_MQTT_QOS_0, false, 1000) == KII_ERR_FAIL );
        CHECK( kii_mqtt_publish(&kii, "t", NULL, 1, KII_MQTT_QOS_0, false, 1000) == KII_ERR_FAIL );
        CHECK( kii_mqtt_publish(&kii, "t", "x", 1, (kii_mqtt_qos_t)2, false, 1000) == KII_ERR_FAIL );
        const std::string too_long(65536, 't');
        CHECK( kii_mqtt_publish(&kii, too_long.c_str(), "x", 1, KII_MQTT_QOS_0, false, 1000) == KII_ERR_TOO_LARGE_DATA );
        // The longest remaining length four bytes carry is 268435455, which
        // the topic's length and the topic come out of, and at QoS 1 the
        // packet identifier too.
        const size_t qos0_most = 268435455 - 2 - 1;
        CHECK( kii_mqtt_publish(&kii, "t", "x", qos0_most + 1, KII_MQTT_QOS_0, false, 1000) == KII_ERR_TOO_LARGE_DATA );
        CHECK( kii_mqtt_publish(&kii, "t", "x", qos0_most - 1, KII_MQTT_QOS_1, false, 1000) == KII_ERR_TOO_LARGE_DATA );
        CHECK( now_ms == 0 );
        CHECK( kii._mqtt_pub_state == KII_MQTT_PUB_FREE );

        kii_set_mqtt_lock(&kii, NULL);
        CHECK( kii_mqtt_publish(&kii, "t", "x", 1, KII_MQTT_QOS_0, false, 1000) == KII_ERR_FAIL );
        CHECK( sent.empty() );
    }

    SECTION("refuses before the task is started") {
        kii._mqtt_pub_open = false;
        CHECK( kii_mqtt_publish(&kii, "t", "x", 1, KII_MQTT_QOS_0, false, 1000) == KII_ERR_FAIL );
        CHECK( now_ms == 0 );
    }

    CHECK( held == 0 );
}

// A receive with nothing arriving lasts its timeout, so a message given then
// waited that long. With a socket that can wait for a packet without receiving
// it, the task waits a turn at a time, and sends the message at the next.
TEST_CASE( "With a socket that can wait, the task waits for a packet a turn at a time" ) {
    char mqtt_buff[256];
    kii_t kii;
    kii_init(&kii);
    khct::cb::MqttCtx mqtt_ctx;
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    mqtt_ctx.set_buff(mqtt_buff, sizeof(mqtt_buff));
    mqtt_ctx.set_to_recv(15);
    kii._keep_alive_interval = 0;
    khct::cb::LockCtx lock;
    kii_set_mqtt_lock(&kii, lock.get());
    int task_waits = 0;
    khct::cb::SystemCtx sys;
    sys.on_delay_ms = [&task_waits](uint32_t) { ++task_waits; };
    sys.ops.monotonic_ms = NULL;
    kii_set_system(&kii, sys.system());
    mqtt_ctx.set_system(sys.system());

    mqtt_ctx.ops.recv_wait = khct::cb::mock_recv_wait;
    // The turns it waited, and in which one, from 1, a packet arrives, or a
    // message is given to send.
    std::vector<uint32_t> turns;
    size_t packet_at = 0;
    size_t message_at = 0;
    mqtt_ctx.on_recv_wait = [&](uint32_t timeout_ms) {
        turns.push_back(timeout_ms);
        if (turns.size() == message_at) {
            kii._mqtt_pub_state = KII_MQTT_PUB_QUEUED;
        }
        return turns.size() == packet_at;
    };
    int receives = 0;
    const std::string pingresp("\xd0\x00", 2);
    size_t served = 0;
    mqtt_ctx.on_recv = [&](void*, char* buffer, size_t length_to_read, size_t* out_actual_length) {
        ++receives;
        if (served == pingresp.size()) {
            return EBISU_SOCK_FAIL;
        }
        *out_actual_length = pingresp.copy(buffer, length_to_read, served);
        served += *out_actual_length;
        return EBISU_SOCK_OK;
    };

    mqtt_state_t state;
    _init_mqtt_state(&kii, &state);
    as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
    // As kii is built. A packet or a message comes at the fourth turn at the
    // latest, which has to be within the receive timeout.
    const uint32_t turn = KII_MQTT_RECV_WAIT_TURN_MS;
    REQUIRE( 4 * turn < 15000 );
    REQUIRE( 15000 % turn == 0 );
    // Each step of the task's waits a turn, the client's wait given a turn's
    // timeout, so that a message given meanwhile is sent at the next step.
    auto steps = [&state](size_t n) {
        for (size_t i = 0; i < n; ++i) {
            _mqtt_state_recv_ready(&state);
        }
    };

    SECTION("for the receive timeout, with nothing arriving, without receiving") {
        steps(15000 / turn);
        CHECK( turns == std::vector<uint32_t>(15000 / turn, turn) );
        CHECK( receives == 0 );
        CHECK( state.info.task_state == KII_MQTT_ST_RECV_READY );
        // As a receive that timed out, with no wait after it.
        CHECK( mqtt_ctx.kmqtt._elapsed_ms == 15000 );
        CHECK( task_waits == 0 );
    }

    SECTION("until a packet arrives, which it then receives") {
        packet_at = 3;
        mqtt_ctx.kmqtt._pingresp_received = false;
        steps(3);
        CHECK( turns.size() == 3 );
        CHECK( receives == 2 );
        CHECK( mqtt_ctx.kmqtt._pingresp_received );
        CHECK( state.info.task_state == KII_MQTT_ST_RECV_READY );
    }

    SECTION("until a message is given, which it then sends") {
        message_at = 4;
        steps(4);
        CHECK( turns.size() == 4 );
        CHECK( receives == 0 );
        CHECK( mqtt_ctx.kmqtt._elapsed_ms == 4 * turn );
        CHECK( task_waits == 0 );
        CHECK( state.info.task_state == KII_MQTT_ST_RECV_READY );
        _mqtt_state_recv_ready(&state);
        CHECK( state.info.task_state == KII_MQTT_ST_SEND_PUBLISH );
        CHECK( turns.size() == 4 );
    }

    SECTION("for ever without a receive timeout") {
        mqtt_ctx.set_to_recv(0);
        packet_at = 1000;
        steps(1000);
        CHECK( turns == std::vector<uint32_t>(1000, turn) );
        CHECK( receives == 2 );
    }

    // Where no message can be given, the step waits as long as a receive
    // does. The client's wait, with a socket that can wait, still waits a
    // turn at a time, then receives what has arrived.
    SECTION("not without a lock") {
        kii_set_mqtt_lock(&kii, NULL);
        mqtt_ctx.kmqtt._pingresp_received = false;
        packet_at = 3;
        _mqtt_state_recv_ready(&state);
        CHECK( turns == std::vector<uint32_t>(3, turn) );
        CHECK( receives == 2 );
        CHECK( mqtt_ctx.kmqtt._pingresp_received );
    }
}
