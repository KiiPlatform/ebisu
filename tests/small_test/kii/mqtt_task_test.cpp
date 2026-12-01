// The MQTT task: starting it, its endpoint, its keep-alive, its waits, and
// what it says of its connection, run over sockets of the test's own.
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


TEST_CASE( "kii_start_push_task reports a task it could not create" ) {
    char buff[64];
    kii_t kii;
    kii_init(&kii);
    test_task_needs::set_push_needs(&kii, buff, sizeof(buff));

    SECTION("task created") {
        test_callbacks::TaskCreations tasks;
        test_callbacks::SystemCtx kii_sys;
        kii_sys.on_task_create = tasks.creator();
        kii_set_system(&kii, kii_sys.system());
        CHECK( kii_start_push_task(&kii, 300) == KII_ERR_OK );
        CHECK( tasks.calls == 1 );
        CHECK( tasks.name == KII_TASK_NAME_MQTT );
        CHECK( tasks.entry_param == &kii );
    }

    SECTION("task not created") {
        test_callbacks::TaskCreations tasks(EBISU_TASK_FAIL);
        test_callbacks::SystemCtx kii_sys;
        kii_sys.on_task_create = tasks.creator();
        kii_set_system(&kii, kii_sys.system());
        CHECK( kii_start_push_task(&kii, 300) == KII_ERR_CREATE_TASK );
        CHECK( tasks.calls == 1 );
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
    test_task_needs::set_push_needs(&kii, buff, sizeof(buff));
    test_mqtt_ctx::MqttCtx mqtt_ctx;
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    test_callbacks::TaskCreations tasks;
    test_callbacks::SystemCtx kii_sys;
    kii_sys.on_task_create = tasks.creator();
    kii_set_system(&kii, kii_sys.system());
    mqtt_ctx.set_system(kii_sys.system());
    test_http_script::HttpCtx http_ctx;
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
        CHECK( tasks.calls == 0 );
        kii = complete;
        kii_sys.ops = sys_ops;
        http_ctx.http_ops = http_ops;
        mqtt_ctx.mqtt_ops = mqtt_ops;
        mqtt_ctx.kmqtt.base.ops = &mqtt_ctx.mqtt_ops;
    }

    CHECK( kii_start_push_task(&kii, 300) == KII_ERR_OK );
    CHECK( tasks.calls == 1 );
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
    test_task_needs::set_push_needs(&kii, buff, sizeof(buff));
    kii_set_cb_task_continue(&kii, stop_task, NULL);
    test_callbacks::TaskCreations tasks;
    test_callbacks::SystemCtx kii_sys;
    kii_sys.on_task_create = tasks.creator();
    kii_set_system(&kii, kii_sys.system());

    SECTION("until it has ended") {
        REQUIRE( kii_start_push_task(&kii, 300) == KII_ERR_OK );

        CHECK( kii_start_push_task(&kii, 60) == KII_ERR_FAIL );
        CHECK( tasks.calls == 1 );
        CHECK( kii._keep_alive_interval == 300 );

        tasks.entry(tasks.entry_param);
        CHECK( kii_start_push_task(&kii, 60) == KII_ERR_OK );
        CHECK( tasks.calls == 2 );
        CHECK( kii._keep_alive_interval == 60 );
    }

    SECTION("but not from its exit callback") {
        RestartCtx restart = { &kii, KII_ERR_FAIL };
        kii_set_cb_task_exit(&kii, restart_on_exit, &restart);
        REQUIRE( kii_start_push_task(&kii, 300) == KII_ERR_OK );

        tasks.entry(tasks.entry_param);
        CHECK( restart.result == KII_ERR_OK );
        CHECK( tasks.calls == 2 );
    }

    SECTION("but not after a task that could not be created") {
        tasks.result = EBISU_TASK_FAIL;
        REQUIRE( kii_start_push_task(&kii, 300) == KII_ERR_CREATE_TASK );

        tasks.result = EBISU_TASK_OK;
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

    test_http_script::HttpCtx http_ctx;
    kii_set_http(&kii, http_ctx.http());
    kii_set_system(&kii, test_callbacks::delay_only_system());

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
    test_http_script::HttpCtx http_ctx;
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

// CONNECT carries the keep-alive in 16 bits, and it was written there with no
// check, so 70000 reached the broker as 4464 while the task pinged every 70000
// seconds, and the broker dropped the connection in between.
TEST_CASE( "MQTT keep-alive interval range" ) {
    char buff[1024];
    char mqtt_buff[1024];

    kii_t kii;
    kii_init(&kii);
    test_task_needs::set_push_needs(&kii, buff, sizeof(buff));
    // A receive timeout below any keep-alive but 1.
    test_mqtt_ctx::MqttCtx mqtt_ctx(1);
    mqtt_ctx.set_buff(mqtt_buff, sizeof(mqtt_buff));
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    test_callbacks::TaskCreations tasks;
    test_callbacks::SystemCtx kii_sys;
    kii_sys.on_task_create = tasks.creator();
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
            tasks.calls = 0;
            CHECK( kii_start_push_task(&kii, c.interval) == KII_ERR_OK );
            CHECK( tasks.calls == 1 );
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
            tasks.calls = 0;
            CHECK( kii_start_push_task(&kii, interval) == KII_ERR_FAIL );
            CHECK( tasks.calls == 0 );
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
    test_task_needs::set_push_needs(&kii, buff, sizeof(buff));
    test_mqtt_ctx::MqttCtx mqtt_ctx;
    mqtt_ctx.set_buff(mqtt_buff, sizeof(mqtt_buff));
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    test_callbacks::TaskCreations tasks;
    test_callbacks::SystemCtx sys;
    sys.on_task_create = tasks.creator();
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
    CHECK( tasks.calls == 1 );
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
    test_mqtt_ctx::MqttCtx mqtt_ctx;
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    kii_set_system(&kii, test_callbacks::delay_only_system());
    mqtt_ctx.set_system(test_callbacks::delay_only_system());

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
    test_mqtt_ctx::MqttCtx mqtt_ctx;
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    kii_set_site(&kii, "api.kii.com");
    kii_set_app_id(&kii, "dummyAppID");
    kii_set_buff(&kii, buff, sizeof(buff));
    mqtt_ctx.set_buff(mqtt_buff, sizeof(mqtt_buff));
    kii_set_system(&kii, test_callbacks::delay_only_system());
    mqtt_ctx.set_system(test_callbacks::delay_only_system());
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
    test_http_script::HttpCtx http_ctx;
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
    test_mqtt_ctx::MqttCtx mqtt_ctx;
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    kii_set_site(&kii, "api.kii.com");
    kii_set_app_id(&kii, "dummyAppID");
    kii_set_buff(&kii, kii_buff, sizeof(kii_buff));
    mqtt_ctx.set_buff(mqtt_buff, sizeof(mqtt_buff));
    kii_set_system(&kii, test_callbacks::delay_only_system());
    mqtt_ctx.set_system(test_callbacks::delay_only_system());
    test_http_script::HttpScript http;
    http.attach(&kii);

    const std::string endpoint =
        "{\"installationID\":\"ins.1\",\"username\":\"user.1\",\"password\":\"pass.1\","
        "\"mqttTopic\":\"topic.1\",\"host\":\"mqtt.example.com\",\"portTCP\":1883,"
        "\"portSSL\":8883,\"portWS\":12470,\"portWSS\":12473,\"ttl\":2147483647}";
    // Onboarding: a single request, authorized with the app's ID.
    auto onboard = [&](const std::string& onboarding_body) {
        http.responses.push_back(test_http_script::http_response(200, onboarding_body));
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
        CHECK( test_http_script::contains(http.requests[1],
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
    test_callbacks::SystemCtx sys;
    sys.on_delay_ms = [&now](uint32_t ms) { now += ms; };
    sys.on_monotonic_ms = [&now]() { return now; };
    kii_set_system(&kii, sys.system());
    REQUIRE( kii_set_request_timeout(&kii, 1) == KII_ERR_OK );

    // Kii Cloud answers a byte every 100 ms, timed by khc's system.
    test_http_script::HttpScript script;
    script.attach(&kii);
    khc_set_system(&script.khc, sys.system());
    script.responses = { test_http_script::http_response(201, "{\"installationID\":\"ins.1\"}") };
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
    test_callbacks::LockCtx lock;
    lock.on_lock = [&]() { ++depth; ++taken; };
    lock.on_unlock = [&]() { --depth; };
    std::vector<int> depth_at_delay;
    test_callbacks::SystemCtx sys;
    sys.on_delay_ms = [&](uint32_t) { depth_at_delay.push_back(depth); };
    kii_set_system(&kii, sys.system());
    test_http_script::HttpScript script;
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
    const std::string installed = test_http_script::http_response(201, "{\"installationID\":\"ins.1\"}");
    const std::string endpoint = test_http_script::http_response(200,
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
        script.responses = { test_http_script::http_response(503, "{}"), test_http_script::http_response(404, "{}") };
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
    test_mqtt_ctx::MqttCtx mqtt_ctx;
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
        test_callbacks::SystemCtx sys;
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
        test_callbacks::SystemCtx sys;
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
    test_mqtt_ctx::MqttCtx mqtt_ctx;
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    mqtt_ctx.set_buff(mqtt_buff, sizeof(mqtt_buff));
    kii_set_cb_mqtt_message(&kii, test_callbacks::cb_push, NULL);
    mqtt_ctx.set_to_recv(15);
    strcpy(kii._author.author_id, "th.1");
    int tasks = 0;
    test_callbacks::SystemCtx sys;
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
        test_http_script::HttpCtx http_ctx;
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
    test_mqtt_ctx::MqttCtx mqtt_ctx;
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    strcpy(kii._author.author_id, "th.1");
    // The client checks CONNECT fits before it connects.
    char mqtt_buff[256];
    mqtt_ctx.set_buff(mqtt_buff, sizeof(mqtt_buff));
    RetryCtx ctx = {};
    mqtt_ctx.on_connect = [&ctx](void*, const char* host, uint16_t port) {
        return retry_connect_fail(&ctx, host, port);
    };
    test_callbacks::SystemCtx sys;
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
    test_mqtt_ctx::MqttCtx mqtt_ctx;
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
    test_callbacks::SystemCtx sys;
    sys.on_delay_ms = [&ctx](uint32_t ms) { retry_delay(ms, &ctx); };
    kii_set_system(&kii, sys.system());
    mqtt_ctx.set_system(sys.system());
    kii_set_cb_task_continue(&kii, retry_continue, &ctx);

    // The broker is out of reach, and Kii Cloud says to try later.
    test_http_script::HttpCtx http_ctx;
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
    test_mqtt_ctx::MqttCtx mqtt_ctx;
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    kii_set_site(&kii, "api.kii.com");
    kii_set_app_id(&kii, "dummyAppID");
    kii_set_buff(&kii, buff, sizeof(buff));
    mqtt_ctx.set_buff(mqtt_buff, sizeof(mqtt_buff));
    kii_set_system(&kii, test_callbacks::delay_only_system());
    mqtt_ctx.set_system(test_callbacks::delay_only_system());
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
    test_http_script::HttpCtx http_ctx;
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

    test_callbacks::PushCtx push_ctx;
    push_ctx.on_push = [](const kii_mqtt_message_t*) {};
    kii_set_cb_mqtt_message(&kii, test_callbacks::cb_push, &push_ctx);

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
    test_mqtt_ctx::MqttCtx mqtt_ctx;
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    mqtt_ctx.set_buff(mqtt_buff, sizeof(mqtt_buff));
    kii_set_system(&kii, test_callbacks::delay_only_system());
    mqtt_ctx.set_system(test_callbacks::delay_only_system());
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
    test_mqtt_ctx::MqttCtx mqtt_ctx;
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    mqtt_ctx.set_buff(mqtt_buff, sizeof(mqtt_buff));
    strcpy(kii._author.author_id, "th.1");
    uint64_t now_ms = 0;
    test_callbacks::SystemCtx sys;
    sys.on_monotonic_ms = [&now_ms]() { return now_ms; };
    sys.on_delay_ms = [&now_ms](uint32_t ms) { now_ms += ms; };
    kii_set_system(&kii, sys.system());
    mqtt_ctx.set_system(sys.system());
    test_callbacks::PushCtx push_ctx;
    int pushed = 0;
    push_ctx.on_push = [&pushed](const kii_mqtt_message_t*) { ++pushed; };
    kii_set_cb_mqtt_message(&kii, test_callbacks::cb_push, &push_ctx);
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
    // once the keep-alive less the receive timeout is over, or, with a socket
    // that can wait and a receive timeout no longer than half the
    // keep-alive, once the keep-alive is.
    auto pinged = [&](uint16_t keep_alive, uint32_t to_recv) {
        mqtt_ctx.set_to_recv(to_recv);
        kii._keep_alive_interval = keep_alive;
        _init_mqtt_state(&kii, &state);
        as_connected(&state, mqtt_ctx, KII_MQTT_ST_RECV_READY);
        // PINGREQ due, by the clock or without one: the client's wait sends
        // it.
        const bool at_keep_alive = mqtt_ctx.ops.recv_wait != nullptr && to_recv <= keep_alive / 2u;
        const uint32_t due_ms =
            (at_keep_alive || to_recv >= keep_alive ? keep_alive : keep_alive - to_recv) * 1000 + 1;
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
        mqtt_ctx.ops.recv_wait = test_callbacks::mock_recv_wait;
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
            mqtt_ctx.ops.recv_wait = test_callbacks::mock_recv_wait;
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
    test_mqtt_ctx::MqttCtx mqtt_ctx;
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    mqtt_ctx.set_buff(mqtt_buff, sizeof(mqtt_buff));
    kii._keep_alive_interval = 300;
    mqtt_ctx.set_to_recv(15);
    // PINGREQ is due 285 seconds after the last packet: the keep-alive less
    // the time a receive may take.
    const uint64_t due_ms = 285 * 1000;


    uint64_t now_ms = 1000;
    test_callbacks::SystemCtx sys;
    sys.on_monotonic_ms = [&now_ms] { return now_ms; };
    kii_set_system(&kii, sys.system());
    mqtt_ctx.set_system(sys.system());

    test_callbacks::PushCtx push_ctx;
    kii_set_cb_mqtt_message(&kii, test_callbacks::cb_push, &push_ctx);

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
    test_mqtt_ctx::MqttCtx mqtt_ctx;
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    kii_set_site(&kii, "api.kii.com");
    kii_set_app_id(&kii, "dummyAppID");
    kii_set_buff(&kii, buff, sizeof(buff));
    mqtt_ctx.set_buff(mqtt_buff, sizeof(mqtt_buff));
    kii_set_system(&kii, test_callbacks::delay_only_system());
    mqtt_ctx.set_system(test_callbacks::delay_only_system());
    kii._keep_alive_interval = 300;
    // A receive timeout below the keep-alive, which kmqtt needs to connect.
    mqtt_ctx.set_to_recv(15);
    strcpy(kii._author.author_id, "th.1");
    strcpy(kii._author.access_token, "the-access-token");
    test_callbacks::LoggerCtx log;
    CHECK( kii._logger == nullptr );
    kii_set_logger(&kii, log.get());
    CHECK( kii._logger == log.get() );

    test_http_script::HttpCtx http_ctx;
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
    typedef test_callbacks::LoggerCtx::Lines Lines;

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

// A receive with nothing arriving lasts its timeout, so a message given then
// waited that long. With a socket that can wait for a packet without receiving
// it, the task waits a turn at a time, and sends the message at the next.
TEST_CASE( "With a socket that can wait, the task waits for a packet a turn at a time" ) {
    char mqtt_buff[256];
    kii_t kii;
    kii_init(&kii);
    test_mqtt_ctx::MqttCtx mqtt_ctx;
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    mqtt_ctx.set_buff(mqtt_buff, sizeof(mqtt_buff));
    mqtt_ctx.set_to_recv(15);
    kii._keep_alive_interval = 0;
    test_callbacks::LockCtx lock;
    kii_set_mqtt_lock(&kii, lock.get());
    int task_waits = 0;
    test_callbacks::SystemCtx sys;
    sys.on_delay_ms = [&task_waits](uint32_t) { ++task_waits; };
    sys.ops.monotonic_ms = NULL;
    kii_set_system(&kii, sys.system());
    mqtt_ctx.set_system(sys.system());

    mqtt_ctx.ops.recv_wait = test_callbacks::mock_recv_wait;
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
