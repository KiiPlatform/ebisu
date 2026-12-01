// What CONNECT and SUBSCRIBE carry, as the MQTT task sends them.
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


// CONNECT names MQTT 3.1.1, where it used to name 3.1, which a broker with
// nothing later can still be given.
TEST_CASE( "The version of MQTT CONNECT names" ) {
    char mqtt_buff[1024];
    kii_t kii;
    kii_init(&kii);
    test_mqtt_ctx::MqttCtx mqtt_ctx;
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
    test_mqtt_ctx::MqttCtx mqtt_ctx;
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
    test_mqtt_ctx::MqttCtx mqtt_ctx;
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    mqtt_ctx.set_buff(mqtt_buff, sizeof(mqtt_buff));
    kii._keep_alive_interval = 300;
    // A receive timeout below the keep-alive, which kmqtt needs to connect.
    mqtt_ctx.set_to_recv(15);
    kii_set_system(&kii, test_callbacks::delay_only_system());
    mqtt_ctx.set_system(test_callbacks::delay_only_system());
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
    test_mqtt_ctx::MqttCtx mqtt_ctx;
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
