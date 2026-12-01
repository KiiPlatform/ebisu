#include "catch_amalgamated.hpp"
#include <kmqtt.h>
#include "kmqtt_impl.h"
#include "test_callbacks.h"

#include <stdint.h>
#include <string.h>
#include <functional>
#include <string>
#include <utility>
#include <vector>

// kmqtt as an ebisu_mqtt_t, on a socket of the test's: what it sends, and what
// it makes of what the broker sends.

namespace {

std::string bytes(std::initializer_list<int> list) {
    std::string s;
    for (int b : list) {
        s += (char)b;
    }
    return s;
}

std::string string_field(const std::string& s) {
    return bytes({ (int)(s.size() >> 8), (int)(s.size() & 0xff) }) + s;
}

// A packet: its first byte, its remaining length, and the rest.
std::string packet(int byte1, const std::string& rest) {
    std::string p(1, (char)byte1);
    size_t length = rest.size();
    do {
        char b = length % 128;
        length /= 128;
        if (length > 0) {
            b |= 0x80;
        }
        p += b;
    } while (length > 0);
    return p + rest;
}

const std::string CONNACK_ACCEPTED = bytes({ 0x20, 0x02, 0x00, 0x00 });

struct Broker {
    test_callbacks::SockCtx ctx;
    // What the broker sends, read as it is asked for, and what kmqtt sent.
    std::string to_send;
    size_t served = 0;
    std::string received;
    // Once to_send is served: the end of the stream, or a receive timeout.
    bool closes = false;
    int connects = 0;
    int closed = 0;
    std::string host;
    uint16_t port = 0;
    std::vector<uint32_t> recv_waits;
    std::vector<uint32_t> delays;
    test_callbacks::SystemCtx sys;

    Broker() {
        ctx.on_connect = [this](void*, const char* h, uint16_t p) {
            ++connects;
            host = h;
            port = p;
            return EBISU_SOCK_OK;
        };
        ctx.on_send = [this](void*, const char* buffer, size_t length, size_t* out_sent) {
            received.append(buffer, length);
            *out_sent = length;
            return EBISU_SOCK_OK;
        };
        ctx.on_recv = [this](void*, char* buffer, size_t length, size_t* out_actual) {
            if (served == to_send.size()) {
                *out_actual = 0;
                return closes ? EBISU_SOCK_OK : EBISU_SOCK_FAIL;
            }
            *out_actual = to_send.copy(buffer, length, served);
            served += *out_actual;
            return EBISU_SOCK_OK;
        };
        ctx.on_close = [this](void*) {
            ++closed;
            return EBISU_SOCK_OK;
        };
        sys.on_delay_ms = [this](uint32_t ms) { delays.push_back(ms); };
        // Without a clock, the time is what kmqtt adds up, which a test sets.
        sys.ops.monotonic_ms = NULL;
    }

    // Whether recv_wait would find something: what is left to serve.
    void can_wait() {
        ctx.ops.recv_wait = test_callbacks::mock_recv_wait;
        ctx.on_recv_wait = [this](uint32_t timeout_ms) {
            recv_waits.push_back(timeout_ms);
            return served < to_send.size() || closes;
        };
    }
};

struct Handled {
    std::vector<std::pair<std::string, std::string>> messages;
    std::vector<ebisu_mqtt_message_t> headers;
    std::vector<uint16_t> pubacks;
    std::vector<size_t> dropped;
    ebisu_mqtt_handler_t handler;

    Handled() {
        handler.on_message = [](const ebisu_mqtt_message_t* m, void* userdata) {
            Handled* h = (Handled*)userdata;
            h->messages.push_back(std::make_pair(std::string(m->topic, m->topic_length),
                    std::string(m->payload, m->payload_length)));
            h->headers.push_back(*m);
        };
        handler.on_puback = [](uint16_t id, void* userdata) {
            ((Handled*)userdata)->pubacks.push_back(id);
        };
        handler.on_dropped = [](size_t length, void* userdata) {
            ((Handled*)userdata)->dropped.push_back(length);
        };
        handler.userdata = this;
    }
};

struct Client {
    char buff[256];
    kmqtt_t mqtt;
    Broker broker;
    ebisu_mqtt_connect_t c;
    ebisu_mqtt_status_t status;
    Handled handled;

    Client() {
        kmqtt_init(&mqtt);
        kmqtt_set_socket(&mqtt, broker.ctx.socket(), 15);
        kmqtt_set_buff(&mqtt, buff, sizeof(buff));
        kmqtt_set_system(&mqtt, broker.sys.system());
        c.host = "broker.example.com";
        c.port = 8883;
        c.tls = true;
        c.version = EBISU_MQTT_VERSION_3_1_1;
        c.client_id = "client";
        c.username = "user";
        c.password = "PASSWORD-SECRET";
        c.keep_alive_sec = 300;
        c.clean_session = true;
        c.will = NULL;
        memset(&status, 0x5a, sizeof(status));
    }

    ebisu_mqtt_t* self() {
        return &mqtt.base;
    }

    ebisu_mqtt_code_t connect() {
        return mqtt.base.ops->connect(&mqtt.base, &c, &status);
    }

    // Connected and accepted, with nothing sent or served yet after it.
    void connected() {
        broker.to_send = CONNACK_ACCEPTED;
        REQUIRE( connect() == EBISU_MQTT_OK );
        broker.to_send.clear();
        broker.served = 0;
        broker.received.clear();
    }

    ebisu_mqtt_code_t wait(uint32_t timeout_ms = 100) {
        return mqtt.base.ops->wait(&mqtt.base, timeout_ms, &handled.handler, &status);
    }

    ebisu_mqtt_code_t publish(const char* topic, const std::string& payload, uint8_t qos,
            uint16_t* out_id = NULL, uint16_t id = 0, bool dup = false) {
        ebisu_mqtt_message_t m;
        m.topic = topic;
        m.topic_length = strlen(topic);
        m.payload = payload.data();
        m.payload_length = payload.size();
        m.qos = qos;
        m.retain = false;
        m.dup = dup;
        m.packet_id = id;
        return mqtt.base.ops->publish(&mqtt.base, &m, out_id, &status);
    }
};

}

TEST_CASE( "kmqtt connects, sends CONNECT and takes CONNACK" ) {
    Client k;
    k.broker.to_send = CONNACK_ACCEPTED;

    SECTION("MQTT 3.1.1, with credentials") {
        CHECK( k.connect() == EBISU_MQTT_OK );
        CHECK( k.broker.host == "broker.example.com" );
        CHECK( k.broker.port == 8883 );
        const std::string expected = packet(0x10, string_field("MQTT") + bytes({ 0x04, 0xc2, 0x01, 0x2c }) +
                string_field("client") + string_field("user") + string_field("PASSWORD-SECRET"));
        CHECK( k.broker.received == expected );
        CHECK( k.status.connack == 0 );
        CHECK( !k.status.session_present );
        CHECK( k.status.sock_error == EBISU_SOCK_ERROR_NONE );
    }

    SECTION("MQTT 3.1, without credentials, keeping the session") {
        k.c.version = EBISU_MQTT_VERSION_3_1;
        k.c.username = NULL;
        k.c.password = NULL;
        k.c.clean_session = false;
        k.c.keep_alive_sec = 0;
        CHECK( k.connect() == EBISU_MQTT_OK );
        CHECK( k.broker.received == packet(0x10, string_field("MQIsdp") +
                bytes({ 0x03, 0x00, 0x00, 0x00 }) + string_field("client")) );
    }

    SECTION("with a will, its QoS and retain") {
        ebisu_mqtt_message_t will;
        will.topic = "w";
        will.topic_length = 1;
        will.payload = "gone";
        will.payload_length = 4;
        will.qos = 1;
        will.retain = true;
        will.dup = false;
        will.packet_id = 0;
        k.c.will = &will;
        CHECK( k.connect() == EBISU_MQTT_OK );
        CHECK( k.broker.received == packet(0x10, string_field("MQTT") +
                bytes({ 0x04, 0xc2 | 0x04 | 0x08 | 0x20, 0x01, 0x2c }) + string_field("client") +
                string_field("w") + string_field("gone") + string_field("user") +
                string_field("PASSWORD-SECRET")) );
    }

    SECTION("the password is cleared from the buffer once sent") {
        CHECK( k.connect() == EBISU_MQTT_OK );
        CHECK( std::string(k.buff, sizeof(k.buff)).find("PASSWORD-SECRET") == std::string::npos );
    }

    SECTION("Session Present, for a session kept") {
        k.c.clean_session = false;
        k.broker.to_send = bytes({ 0x20, 0x02, 0x01, 0x00 });
        CHECK( k.connect() == EBISU_MQTT_OK );
        CHECK( k.status.session_present );
    }
}

TEST_CASE( "kmqtt says why a connection didn't come about" ) {
    Client k;

    SECTION("refused, with CONNACK's code, the connection closed") {
        for (int code = 1; code <= 5; ++code) {
            INFO( "code " << code );
            Client r;
            r.broker.to_send = bytes({ 0x20, 0x02, 0x00, code });
            CHECK( r.connect() == EBISU_MQTT_ERR_REFUSED );
            CHECK( r.status.connack == code );
            CHECK( r.broker.closed == 1 );
            CHECK( !r.mqtt._mqtt_connected );
        }
    }

    SECTION("not connected, as the socket says") {
        k.broker.ctx.on_connect = [](void*, const char*, uint16_t) { return EBISU_SOCK_FAIL; };
        k.broker.ctx.on_last_error = [](long* out_detail) {
            *out_detail = -2;
            return EBISU_SOCK_ERROR_DNS;
        };
        CHECK( k.connect() == EBISU_MQTT_ERR_CONNECT );
        CHECK( k.status.sock_error == EBISU_SOCK_ERROR_DNS );
        CHECK( k.status.sock_error_detail == -2 );
        CHECK( k.status.connack == -1 );
        // Nothing to close.
        CHECK( k.broker.closed == 0 );
    }

    SECTION("lost before CONNACK") {
        k.broker.closes = true;
        CHECK( k.connect() == EBISU_MQTT_ERR_RECV );
        CHECK( k.status.connack == -1 );
        CHECK( k.broker.closed == 1 );
    }

    SECTION("sending failed") {
        k.broker.ctx.on_send = [](void*, const char*, size_t, size_t*) { return EBISU_SOCK_FAIL; };
        CHECK( k.connect() == EBISU_MQTT_ERR_SEND );
        CHECK( k.broker.closed == 1 );
    }

    SECTION("what came wasn't CONNACK, or not as MQTT 3.1.1 has it") {
        const std::pair<std::string, uint32_t> answers[] = {
            { bytes({ 0x90, 0x02, 0x00, 0x00 }), 0x90 },
            { bytes({ 0x20, 0x03, 0x00, 0x00, 0x00 }), 0x20 },
            { bytes({ 0x21, 0x02, 0x00, 0x00 }), 0x21 },
            // Reserved acknowledge flags, and Session Present on a clean
            // session or on a refusal.
            { bytes({ 0x20, 0x02, 0x02, 0x00 }), 0x20 },
            { bytes({ 0x20, 0x02, 0x80, 0x00 }), 0x20 },
            { bytes({ 0x20, 0x02, 0x01, 0x00 }), 0x20 },
            { bytes({ 0x20, 0x02, 0x01, 0x05 }), 0x20 },
        };
        for (const auto& a : answers) {
            Client r;
            r.broker.to_send = a.first;
            CHECK( r.connect() == EBISU_MQTT_ERR_PROTOCOL );
            CHECK( r.status.detail == a.second );
            CHECK( r.broker.closed == 1 );
        }
    }

    SECTION("MQTT 3.1 has no acknowledge flags to check") {
        k.c.version = EBISU_MQTT_VERSION_3_1;
        k.broker.to_send = bytes({ 0x20, 0x02, 0xff, 0x00 });
        CHECK( k.connect() == EBISU_MQTT_OK );
        // Nor Session Present: in MQTT 3.1 that byte's low bit isn't one.
        CHECK( !k.status.session_present );
    }

    SECTION("no room for CONNECT in the buffer, connecting to nothing") {
        // 21 bytes, the protocol name and the strings, as kii's task counted.
        const size_t needed = 21 + 4 + strlen("client") + strlen("user") + strlen("PASSWORD-SECRET");
        kmqtt_set_buff(&k.mqtt, k.buff, needed - 1);
        CHECK( k.connect() == EBISU_MQTT_ERR_TOO_LARGE_DATA );
        CHECK( k.broker.connects == 0 );
        kmqtt_set_buff(&k.mqtt, k.buff, needed);
        k.broker.to_send = CONNACK_ACCEPTED;
        CHECK( k.connect() == EBISU_MQTT_OK );
    }

    SECTION("nothing to connect with, or connected already") {
        kmqtt_t none;
        kmqtt_init(&none);
        ebisu_mqtt_status_t status;
        CHECK( none.base.ops->connect(&none.base, &k.c, &status) == EBISU_MQTT_ERR_FAIL );
        k.c.version = (ebisu_mqtt_version_t)5;
        CHECK( k.connect() == EBISU_MQTT_ERR_FAIL );
        k.c.version = EBISU_MQTT_VERSION_3_1_1;
        k.broker.to_send = CONNACK_ACCEPTED;
        REQUIRE( k.connect() == EBISU_MQTT_OK );
        CHECK( k.connect() == EBISU_MQTT_ERR_FAIL );
        CHECK( k.broker.connects == 1 );
    }
}

// kmqtt sends PINGREQ between receives, so one that runs into its timeout has
// to end within the keep-alive. Turned away before the socket is connected,
// as it would be whatever the caller waited.
// What MQTT can't carry is refused before anything is sent, rather than sent
// as a packet the broker would take otherwise: a string's length is two
// bytes, and a will is a message, with a topic and a QoS of 0 or 1.
TEST_CASE( "kmqtt connects and subscribes only with what MQTT can carry" ) {
    const std::string long_string(65536, 'a');
    ebisu_mqtt_message_t will;
    memset(&will, 0, sizeof(will));
    will.topic = "t/will";
    will.topic_length = 6;
    will.payload = "gone";
    will.payload_length = 4;

    SECTION("connect") {
        const struct {
            const char* what;
            std::function<void(Client&)> set;
        } cases[] = {
            { "client identifier", [&](Client& k) { k.c.client_id = long_string.c_str(); } },
            { "user name", [&](Client& k) { k.c.username = long_string.c_str(); } },
            { "password", [&](Client& k) { k.c.password = long_string.c_str(); } },
            { "will without a topic", [&](Client& k) { will.topic = nullptr; will.topic_length = 0; k.c.will = &will; } },
            { "will without its topic", [&](Client& k) { will.topic = nullptr; k.c.will = &will; } },
            { "will's topic", [&](Client& k) { will.topic = long_string.c_str(); will.topic_length = long_string.size(); k.c.will = &will; } },
            { "will's topic a filter", [&](Client& k) { will.topic = "t/#"; will.topic_length = 3; k.c.will = &will; } },
            { "will's payload", [&](Client& k) { will.payload = long_string.c_str(); will.payload_length = long_string.size(); k.c.will = &will; } },
            { "will without its payload", [&](Client& k) { will.payload = nullptr; k.c.will = &will; } },
            { "will at QoS 2", [&](Client& k) { will.qos = 2; k.c.will = &will; } },
        };
        for (const auto& t : cases) {
            INFO( t.what );
            Client k;
            // Room for all of it, so that it isn't the buffer that refuses.
            std::vector<char> big(4 * 65536);
            kmqtt_set_buff(&k.mqtt, big.data(), big.size());
            t.set(k);
            k.broker.to_send = CONNACK_ACCEPTED;
            CHECK( k.connect() == EBISU_MQTT_ERR_FAIL );
            CHECK( k.broker.connects == 0 );
            CHECK( k.broker.received.empty() );
            will.topic = "t/will";
            will.topic_length = 6;
            will.payload = "gone";
            will.payload_length = 4;
            will.qos = 0;
        }
    }

    SECTION("subscribe") {
        Client k;
        std::vector<char> big(4 * 65536);
        kmqtt_set_buff(&k.mqtt, big.data(), big.size());
        k.connected();
        ebisu_mqtt_subscription_t subs[] = { { "a/b", 0 }, { long_string.c_str(), 0 } };
        uint8_t granted[2];
        CHECK( k.self()->ops->subscribe(k.self(), subs, 2, &k.handled.handler, granted, &k.status) ==
                EBISU_MQTT_ERR_FAIL );
        CHECK( k.broker.received.empty() );
    }
}

TEST_CASE( "kmqtt connects only with a receive timeout below the keep-alive" ) {
    const struct {
        uint16_t keep_alive;
        uint32_t to_recv;
        bool connects;
    } cases[] = {
        { 300, 15, true },
        { 2, 1, true },
        { 0, 0, true },
        { 0, 300, true },
        { 300, 0, false },
        { 300, 300, false },
        { 300, 301, false },
        { 1, 1, false },
    };
    for (const auto& t : cases) {
        INFO( "keep-alive " << t.keep_alive << ", receive timeout " << t.to_recv );
        Client k;
        kmqtt_set_socket(&k.mqtt, k.broker.ctx.socket(), t.to_recv);
        k.c.keep_alive_sec = t.keep_alive;
        k.broker.to_send = CONNACK_ACCEPTED;
        if (t.connects) {
            CHECK( k.connect() == EBISU_MQTT_OK );
            CHECK( k.broker.connects == 1 );
        } else {
            CHECK( k.connect() == EBISU_MQTT_ERR_FAIL );
            CHECK( k.broker.connects == 0 );
            CHECK( k.broker.received.empty() );
            CHECK( k.status.connack == -1 );
        }
    }
}

TEST_CASE( "kmqtt subscribes to topic filters, in one SUBSCRIBE" ) {
    Client k;
    k.connected();
    const ebisu_mqtt_subscription_t subs[] = { { "a/#", 1 }, { "b/+/c", 0 }, { "d", 1 } };
    uint8_t granted[3] = { 0x55, 0x55, 0x55 };

    SECTION("SUBACK gives each its code") {
        k.broker.to_send = packet(0x90, bytes({ 0x00, 0x01, 0x01, 0x00, 0x80 }));
        CHECK( k.self()->ops->subscribe(k.self(), subs, 3, &k.handled.handler, granted, &k.status) ==
                EBISU_MQTT_OK );
        CHECK( k.broker.received == packet(0x82, bytes({ 0x00, 0x01 }) + string_field("a/#") +
                bytes({ 0x01 }) + string_field("b/+/c") + bytes({ 0x00 }) + string_field("d") +
                bytes({ 0x01 })) );
        CHECK( granted[0] == 0x01 );
        CHECK( granted[1] == 0x00 );
        CHECK( granted[2] == 0x80 );
    }

    SECTION("a message before SUBACK is handed over") {
        k.broker.to_send = packet(0x30, string_field("a/x") + "hi") +
            packet(0x90, bytes({ 0x00, 0x01, 0x01, 0x00, 0x01 }));
        CHECK( k.self()->ops->subscribe(k.self(), subs, 3, &k.handled.handler, granted, &k.status) ==
                EBISU_MQTT_OK );
        REQUIRE( k.handled.messages.size() == 1 );
        CHECK( k.handled.messages[0] == std::make_pair(std::string("a/x"), std::string("hi")) );
    }

    // Nothing after it can be trusted, a SUBACK included.
    SECTION("a malformed message before SUBACK ends it, read no further") {
        const std::string malformed = packet(0x30, string_field("a/#") + "x");
        k.broker.to_send = malformed + packet(0x90, bytes({ 0x00, 0x01, 0x01, 0x00, 0x01 }));
        CHECK( k.self()->ops->subscribe(k.self(), subs, 3, &k.handled.handler, granted, &k.status) ==
                EBISU_MQTT_ERR_MALFORMED );
        CHECK( k.broker.served == malformed.size() );
        CHECK( k.broker.closed == 1 );
    }

    SECTION("a SUBACK that isn't the SUBSCRIBE's is refused") {
        const std::string answers[] = {
            // Other identifiers, one with SUBSCRIBE's low byte, a code for
            // each but one, a QoS above the one asked for, and a reserved
            // code.
            packet(0x90, bytes({ 0x00, 0x02, 0x01, 0x00, 0x01 })),
            packet(0x90, bytes({ 0x01, 0x01, 0x01, 0x00, 0x01 })),
            packet(0x90, bytes({ 0x00, 0x01, 0x01, 0x00 })),
            packet(0x90, bytes({ 0x00, 0x01, 0x01, 0x01, 0x01 })),
            packet(0x90, bytes({ 0x00, 0x01, 0x01, 0x00, 0x02 })),
            // Another packet.
            bytes({ 0xd0, 0x00 }),
        };
        for (const std::string& a : answers) {
            Client r;
            r.connected();
            r.broker.to_send = a;
            uint8_t g[3];
            CHECK( r.self()->ops->subscribe(r.self(), subs, 3, &r.handled.handler, g, &r.status) ==
                    EBISU_MQTT_ERR_PROTOCOL );
            CHECK( r.status.detail == (unsigned char)a[0] );
            CHECK( r.broker.closed == 1 );
        }
    }

    SECTION("no room for SUBSCRIBE, sending nothing") {
        // 10 bytes, and 3 more for each filter than its length.
        kmqtt_set_buff(&k.mqtt, k.buff, 10 + 3 * 3 + 3 + 5 + 1 - 1);
        CHECK( k.self()->ops->subscribe(k.self(), subs, 3, &k.handled.handler, granted, &k.status) ==
                EBISU_MQTT_ERR_TOO_LARGE_DATA );
        CHECK( k.broker.received.empty() );
    }

    SECTION("nothing to subscribe to, a QoS of 2, or unconnected") {
        CHECK( k.self()->ops->subscribe(k.self(), subs, 0, &k.handled.handler, granted, &k.status) ==
                EBISU_MQTT_ERR_FAIL );
        const ebisu_mqtt_subscription_t qos2 = { "a", 2 };
        CHECK( k.self()->ops->subscribe(k.self(), &qos2, 1, &k.handled.handler, granted, &k.status) ==
                EBISU_MQTT_ERR_FAIL );
        CHECK( k.broker.received.empty() );
        k.self()->ops->disconnect(k.self());
        k.broker.received.clear();
        CHECK( k.self()->ops->subscribe(k.self(), subs, 3, &k.handled.handler, granted, &k.status) ==
                EBISU_MQTT_ERR_FAIL );
        CHECK( k.broker.received.empty() );
    }
}

TEST_CASE( "kmqtt publishes, giving messages at QoS 1 their packet identifiers" ) {
    Client k;
    k.connected();
    uint16_t id = 0;

    SECTION("at QoS 0, with none") {
        CHECK( k.publish("t", "x", 0, &id) == EBISU_MQTT_OK );
        CHECK( id == 0 );
        CHECK( k.broker.received == packet(0x30, string_field("t") + "x") );
    }

    SECTION("at QoS 1, from 2 on, round to 2 after 65535") {
        CHECK( k.publish("t", "x", 1, &id) == EBISU_MQTT_OK );
        CHECK( id == 2 );
        CHECK( k.broker.received == packet(0x32, string_field("t") + bytes({ 0x00, 0x02 }) + "x") );
        CHECK( k.publish("t", "y", 1, &id) == EBISU_MQTT_OK );
        CHECK( id == 3 );
        k.mqtt._last_id = 65535;
        CHECK( k.publish("t", "z", 1, &id) == EBISU_MQTT_OK );
        CHECK( id == 2 );
    }

    SECTION("sent again, with DUP and the identifier it had") {
        CHECK( k.publish("t", "x", 1, &id, 7, true) == EBISU_MQTT_OK );
        CHECK( id == 7 );
        CHECK( k.broker.received == packet(0x3a, string_field("t") + bytes({ 0x00, 0x07 }) + "x") );
    }

    SECTION("longer than the buffer, a buffer at a time") {
        const std::string payload(1000, 'p');
        CHECK( k.publish("t", payload, 0, &id) == EBISU_MQTT_OK );
        CHECK( k.broker.received == packet(0x30, string_field("t") + payload) );
    }

    SECTION("not to a topic MQTT doesn't allow, nor without its payload, nor unconnected") {
        CHECK( k.publish("a/+", "x", 0) == EBISU_MQTT_ERR_FAIL );
        CHECK( k.publish("", "x", 0) == EBISU_MQTT_ERR_FAIL );
        CHECK( k.publish("t", "x", 2) == EBISU_MQTT_ERR_FAIL );
        // Longer than its two length bytes can say.
        const std::string long_topic(65536, 't');
        CHECK( k.publish(long_topic.c_str(), "x", 0) == EBISU_MQTT_ERR_FAIL );
        // A payload said to be there that isn't.
        ebisu_mqtt_message_t m;
        memset(&m, 0, sizeof(m));
        m.topic = "t";
        m.topic_length = 1;
        m.payload = nullptr;
        m.payload_length = 1;
        CHECK( k.self()->ops->publish(k.self(), &m, nullptr, &k.status) == EBISU_MQTT_ERR_FAIL );
        CHECK( k.broker.received.empty() );
        k.self()->ops->disconnect(k.self());
        CHECK( k.publish("t", "x", 0) == EBISU_MQTT_ERR_FAIL );
    }

    SECTION("not without a buffer to send it through") {
        kmqtt_set_buff(&k.mqtt, k.buff, 0);
        CHECK( k.publish("t", "x", 0) == EBISU_MQTT_ERR_FAIL );
        kmqtt_set_buff(&k.mqtt, nullptr, sizeof(k.buff));
        CHECK( k.publish("t", "x", 0) == EBISU_MQTT_ERR_FAIL );
        CHECK( k.broker.received.empty() );
    }

    // A payload a byte longer than MQTT's remaining length leaves one on "t"
    // at QoS 1, once the packet identifier's two bytes are counted, though it
    // would fit at QoS 0. None of it is read: the bytes behind it, and sends
    // that fail, are for a kmqtt that would send it, so that it reads no
    // further than them.
    SECTION("not longer than MQTT's remaining length carries, the packet identifier counted") {
        static const char payload[sizeof(k.buff)] = { 0 };
        k.broker.ctx.on_send = [](void*, const char*, size_t, size_t*) { return EBISU_SOCK_FAIL; };
        ebisu_mqtt_message_t m;
        memset(&m, 0, sizeof(m));
        m.topic = "t";
        m.topic_length = 1;
        m.payload = payload;
        m.payload_length = 268435455UL - 2 - 1 - 2 + 1;
        m.qos = 1;
        CHECK( k.self()->ops->publish(k.self(), &m, &id, &k.status) == EBISU_MQTT_ERR_TOO_LARGE_DATA );
        CHECK( id == 0 );
        CHECK( k.broker.closed == 0 );
    }

    SECTION("sending failed loses the connection, and gives the identifier") {
        k.broker.ctx.on_send = [](void*, const char*, size_t, size_t*) { return EBISU_SOCK_FAIL; };
        CHECK( k.publish("t", "x", 1, &id) == EBISU_MQTT_ERR_SEND );
        // Part of it may have reached the broker, so sent again it is to
        // carry the same.
        CHECK( id == 2 );
        CHECK( k.broker.closed == 1 );
    }
}

TEST_CASE( "kmqtt hands over the PUBACKs of what it sent on the connection, and no other" ) {
    Client k;
    k.connected();
    uint16_t id = 0;

    SECTION("of none sent, refused") {
        k.broker.to_send = bytes({ 0x40, 0x02, 0x00, 0x02 });
        CHECK( k.wait() == EBISU_MQTT_ERR_PROTOCOL );
        CHECK( k.status.detail == 0x40 );
        CHECK( k.handled.pubacks.empty() );
    }

    SECTION("of each sent, a late one too, but of no other") {
        REQUIRE( k.publish("t", "a", 1, &id) == EBISU_MQTT_OK );
        REQUIRE( k.publish("t", "b", 1, &id) == EBISU_MQTT_OK );
        k.broker.to_send = bytes({ 0x40, 0x02, 0x00, 0x03 }) + bytes({ 0x40, 0x02, 0x00, 0x02 }) +
            bytes({ 0x40, 0x02, 0x00, 0x04 });
        CHECK( k.wait() == EBISU_MQTT_OK );
        CHECK( k.wait() == EBISU_MQTT_OK );
        CHECK( k.handled.pubacks == std::vector<uint16_t>{ 3, 2 } );
        CHECK( k.wait() == EBISU_MQTT_ERR_PROTOCOL );
    }

    SECTION("of the last connection's, no longer") {
        REQUIRE( k.publish("t", "a", 1, &id) == EBISU_MQTT_OK );
        k.self()->ops->disconnect(k.self());
        k.connected();
        k.broker.to_send = bytes({ 0x40, 0x02, 0x00, 0x02 });
        CHECK( k.wait() == EBISU_MQTT_ERR_PROTOCOL );
    }
}

TEST_CASE( "kmqtt's wait hands over messages, and acknowledges those at QoS 1" ) {
    Client k;
    k.connected();

    SECTION("at QoS 1, once handed over") {
        k.broker.to_send = packet(0x3b, string_field("t/1") + bytes({ 0x12, 0x34 }) + "body");
        CHECK( k.wait() == EBISU_MQTT_OK );
        REQUIRE( k.handled.headers.size() == 1 );
        const ebisu_mqtt_message_t& m = k.handled.headers[0];
        CHECK( k.handled.messages[0] == std::make_pair(std::string("t/1"), std::string("body")) );
        CHECK( m.qos == 1 );
        CHECK( m.dup );
        CHECK( m.retain );
        CHECK( m.packet_id == 0x1234 );
        CHECK( k.broker.received == bytes({ 0x40, 0x02, 0x12, 0x34 }) );
    }

    SECTION("too large for the buffer, dropped, and acknowledged all the same") {
        const std::string payload(300, 'p');
        const std::string p = packet(0x32, string_field("t") + bytes({ 0x00, 0x09 }) + payload);
        k.broker.to_send = p + packet(0x30, string_field("u") + "next");
        CHECK( k.wait() == EBISU_MQTT_OK );
        CHECK( k.handled.messages.empty() );
        CHECK( k.handled.dropped == std::vector<size_t>{ 2 + 1 + 2 + 300 } );
        CHECK( k.broker.received == bytes({ 0x40, 0x02, 0x00, 0x09 }) );
        // The next is where it starts.
        CHECK( k.wait() == EBISU_MQTT_OK );
        CHECK( k.handled.messages.size() == 1 );
    }

    SECTION("too large, dropped without on_dropped, which is optional") {
        k.handled.handler.on_dropped = nullptr;
        k.broker.to_send = packet(0x32, string_field("t") + bytes({ 0x00, 0x09 }) + std::string(300, 'p'));
        CHECK( k.wait() == EBISU_MQTT_OK );
        CHECK( k.broker.received == bytes({ 0x40, 0x02, 0x00, 0x09 }) );
    }

    SECTION("malformed, refused") {
        const std::pair<std::string, uint32_t> messages[] = {
            { packet(0x30, string_field("") + "x"), 3 },
            { packet(0x30, string_field("a/#") + "x"), 6 },
            { packet(0x30, bytes({ 0x00, 0x09 }) + "short"), 7 },
            { packet(0x32, string_field("t") + bytes({ 0x00, 0x00 })), 5 },
            // A topic that ends inside a character, which the payload's first
            // byte would end: the topic is checked where it lies in the
            // buffer, with the rest of the packet behind it.
            { packet(0x30, string_field("\xc3") + "\xa9"), 4 },
        };
        for (const auto& m : messages) {
            Client r;
            r.connected();
            r.broker.to_send = m.first;
            CHECK( r.wait() == EBISU_MQTT_ERR_MALFORMED );
            CHECK( r.status.detail == m.second );
            CHECK( r.handled.messages.empty() );
        }
    }

    // The detail is the whole first byte, RETAIN included.
    SECTION("at QoS 2, or DUP at QoS 0, refused") {
        const std::string messages[] = {
            packet(0x34, string_field("t") + bytes({ 0x00, 0x01 }) + "x"),
            packet(0x38, string_field("t") + "x"),
            packet(0x35, string_field("t") + bytes({ 0x00, 0x01 }) + "x"),
            packet(0x39, string_field("t") + "x"),
        };
        for (const std::string& m : messages) {
            Client r;
            r.connected();
            r.broker.to_send = m;
            CHECK( r.wait() == EBISU_MQTT_ERR_PROTOCOL );
            CHECK( r.status.detail == (unsigned char)m[0] );
        }
    }

    SECTION("closed by the broker") {
        k.broker.closes = true;
        CHECK( k.wait() == EBISU_MQTT_ERR_CLOSED );
        CHECK( k.broker.closed == 1 );
    }

    SECTION("nothing, as the receive times out, and kmqtt waits before it receives again") {
        CHECK( k.wait(UINT32_MAX) == EBISU_MQTT_OK );
        CHECK( k.broker.delays == std::vector<uint32_t>{ KMQTT_RECV_AGAIN_WAIT_MS } );
    }

    // On an idle connection the receive keeps timing out, so a socket that
    // can't say whether it did is taken to have.
    SECTION("nothing, on a socket without recv_timed_out, taken for a timeout") {
        k.broker.ctx.ops.recv_timed_out = nullptr;
        CHECK( k.wait() == EBISU_MQTT_OK );
        CHECK( k.broker.closed == 0 );
    }

    SECTION("a receive that failed, as the socket says") {
        k.broker.ctx.on_recv_timed_out = [](void*) { return false; };
        k.broker.ctx.on_last_error = [](long* out_detail) {
            *out_detail = 104;
            return EBISU_SOCK_ERROR_CLOSED;
        };
        CHECK( k.wait() == EBISU_MQTT_ERR_RECV );
        CHECK( k.status.sock_error == EBISU_SOCK_ERROR_CLOSED );
        CHECK( k.status.sock_error_detail == 104 );
        CHECK( k.broker.closed == 1 );
    }
}

TEST_CASE( "kmqtt keeps the connection alive" ) {
    Client k;
    k.connected();
    // 300 seconds, less the receive timeout of 15.
    const uint32_t due_ms = (300 - 15) * 1000 + 1;

    SECTION("PINGREQ once it is due, and not before") {
        k.mqtt._elapsed_ms = due_ms - 1;
        CHECK( k.wait() == EBISU_MQTT_OK );
        CHECK( k.broker.received.empty() );
        k.mqtt._elapsed_ms = due_ms;
        CHECK( k.wait() == EBISU_MQTT_OK );
        CHECK( k.broker.received == bytes({ 0xc0, 0x00 }) );
        CHECK( !k.mqtt._pingresp_received );
    }

    SECTION("its PINGRESP taken") {
        k.mqtt._elapsed_ms = due_ms;
        REQUIRE( k.wait() == EBISU_MQTT_OK );
        k.broker.to_send = bytes({ 0xd0, 0x00 });
        CHECK( k.wait() == EBISU_MQTT_OK );
        CHECK( k.mqtt._pingresp_received );
    }

    SECTION("without its PINGRESP when the next is due, lost") {
        k.mqtt._elapsed_ms = due_ms;
        REQUIRE( k.wait() == EBISU_MQTT_OK );
        k.mqtt._elapsed_ms = due_ms;
        // Received once more, for a PINGRESP behind what came: nothing.
        CHECK( k.wait() == EBISU_MQTT_OK );
        k.mqtt._elapsed_ms = due_ms;
        CHECK( k.wait() == EBISU_MQTT_ERR_PING_TIMEOUT );
        CHECK( k.status.detail == 300 );
        CHECK( k.broker.closed == 1 );
    }

    SECTION("each PINGREQ's PINGRESP received once more for, behind what came") {
        for (int ping = 0; ping < 2; ++ping) {
            INFO( "PINGREQ " << ping );
            k.mqtt._elapsed_ms = due_ms;
            REQUIRE( k.wait() == EBISU_MQTT_OK );
            REQUIRE( k.broker.received == bytes({ 0xc0, 0x00 }) );
            k.broker.received.clear();
            // The next due, and its PINGRESP there to be read.
            k.mqtt._elapsed_ms = due_ms;
            k.broker.to_send = bytes({ 0xd0, 0x00 });
            k.broker.served = 0;
            CHECK( k.wait() == EBISU_MQTT_OK );
            CHECK( k.mqtt._pingresp_received );
        }
    }

    SECTION("without a clock, a message sent counts for the time it takes") {
        k.mqtt._elapsed_ms = due_ms - 1;
        REQUIRE( k.publish("t", "x", 0) == EBISU_MQTT_OK );
        k.broker.received.clear();
        CHECK( k.wait() == EBISU_MQTT_OK );
        CHECK( k.broker.received == bytes({ 0xc0, 0x00 }) );
    }

    SECTION("with a keep-alive of 0, never") {
        Client z;
        z.c.keep_alive_sec = 0;
        z.connected();
        z.mqtt._elapsed_ms = UINT32_MAX;
        CHECK( z.wait() == EBISU_MQTT_OK );
        CHECK( z.broker.received.empty() );
    }
}

// With a socket that can wait, kmqtt receives only once a packet has started
// to arrive, so PINGREQ needn't go a receive timeout before the keep-alive is
// over: it goes at the keep-alive, and the wait ends when it is due. A
// receive of a packet that has started to arrive may still last the receive
// timeout, which the broker's grace of half a keep-alive covers only for a
// timeout no longer than that.
TEST_CASE( "With a socket that can wait, kmqtt sends PINGREQ at the keep-alive" ) {
    Client k;
    k.broker.can_wait();
    k.connected();
    const uint32_t keep_alive_ms = 300 * 1000;

    SECTION("not a receive timeout before it") {
        k.mqtt._elapsed_ms = (300 - 15) * 1000 + 1;
        CHECK( k.wait() == EBISU_MQTT_OK );
        CHECK( k.broker.received.empty() );
        k.mqtt._elapsed_ms = keep_alive_ms;
        CHECK( k.wait() == EBISU_MQTT_OK );
        CHECK( k.broker.received == bytes({ 0xc0, 0x00 }) );
    }

    SECTION("the wait ending when it is due") {
        k.mqtt._elapsed_ms = keep_alive_ms - 2500;
        k.broker.recv_waits.clear();
        CHECK( k.wait(UINT32_MAX) == EBISU_MQTT_OK );
        uint32_t waited = 0;
        for (uint32_t w : k.broker.recv_waits) {
            waited += w;
        }
        CHECK( waited == 2500 );
        CHECK( k.broker.received.empty() );
        CHECK( k.wait(UINT32_MAX) == EBISU_MQTT_OK );
        CHECK( k.broker.received == bytes({ 0xc0, 0x00 }) );
    }

    SECTION("what has come when it is due read, the last PINGREQ's PINGRESP") {
        k.mqtt._elapsed_ms = keep_alive_ms;
        REQUIRE( k.wait() == EBISU_MQTT_OK );
        REQUIRE( k.broker.received == bytes({ 0xc0, 0x00 }) );
        k.broker.received.clear();
        // The next due, and the PINGRESP of the last there to be read.
        k.mqtt._elapsed_ms = keep_alive_ms;
        k.broker.to_send = bytes({ 0xd0, 0x00 });
        k.broker.served = 0;
        CHECK( k.wait() == EBISU_MQTT_OK );
        CHECK( k.mqtt._pingresp_received );
        CHECK( k.broker.served == 2 );
        CHECK( k.broker.received.empty() );
    }

    SECTION("at the keep-alive still, with a receive timeout of half of it") {
        Client l;
        kmqtt_set_socket(&l.mqtt, l.broker.ctx.socket(), 150);
        l.broker.can_wait();
        l.connected();
        l.mqtt._elapsed_ms = (300 - 150) * 1000 + 1;
        CHECK( l.wait() == EBISU_MQTT_OK );
        CHECK( l.broker.received.empty() );
        l.mqtt._elapsed_ms = keep_alive_ms;
        CHECK( l.wait() == EBISU_MQTT_OK );
        CHECK( l.broker.received == bytes({ 0xc0, 0x00 }) );
    }

    SECTION("a receive timeout before it still, with one longer than half the keep-alive") {
        Client l;
        kmqtt_set_socket(&l.mqtt, l.broker.ctx.socket(), 151);
        l.broker.can_wait();
        l.connected();
        l.mqtt._elapsed_ms = (300 - 151) * 1000 + 1;
        CHECK( l.wait() == EBISU_MQTT_OK );
        CHECK( l.broker.received == bytes({ 0xc0, 0x00 }) );
    }
}

TEST_CASE( "With a socket that can wait, kmqtt's wait returns within its timeout" ) {
    Client k;
    k.broker.can_wait();
    k.connected();

    SECTION("a turn at a time, nothing coming") {
        CHECK( k.wait(250) == EBISU_MQTT_OK );
        CHECK( k.broker.recv_waits == std::vector<uint32_t>{ 100, 100, 50 } );
        // Without a receive, nor a wait after it.
        CHECK( k.broker.delays.empty() );
    }

    SECTION("no longer than the receive timeout") {
        k.broker.recv_waits.clear();
        CHECK( k.wait(UINT32_MAX) == EBISU_MQTT_OK );
        uint32_t waited = 0;
        for (uint32_t w : k.broker.recv_waits) {
            waited += w;
        }
        CHECK( waited == 15000 );
    }

    SECTION("a packet as soon as it comes") {
        k.broker.to_send = bytes({ 0xd0, 0x00 });
        CHECK( k.wait(250) == EBISU_MQTT_OK );
        CHECK( k.broker.recv_waits == std::vector<uint32_t>{ 100 } );
        CHECK( k.broker.served == 2 );
    }
}

// After a receive that waited for nothing, on a socket without recv_wait,
// kmqtt waits before it receives again, so that a socket that returns at once
// isn't asked over and over: no longer than the wait asked to last, which a
// caller with something to send soon asks to be short.
TEST_CASE( "kmqtt's wait after a receive that timed out is no longer than asked" ) {
    Client k;
    k.connected();

    CHECK( k.wait(UINT32_MAX) == EBISU_MQTT_OK );
    CHECK( k.broker.delays == std::vector<uint32_t>{ KMQTT_RECV_AGAIN_WAIT_MS } );
    k.broker.delays.clear();
    CHECK( k.wait(100) == EBISU_MQTT_OK );
    CHECK( k.broker.delays == std::vector<uint32_t>{ 100 } );
}

// For a caller without a clock of its own, which may have asked for less than
// kmqtt could wait.
TEST_CASE( "kmqtt's wait says how long it waited" ) {
    Client k;
    k.connected();

    SECTION("without a clock, as it estimates it") {
        // The receive timeout, and the wait after it.
        CHECK( k.wait(UINT32_MAX) == EBISU_MQTT_OK );
        CHECK( k.status.waited_ms == 15000 + KMQTT_RECV_AGAIN_WAIT_MS );
        CHECK( k.wait(100) == EBISU_MQTT_OK );
        CHECK( k.status.waited_ms == 15100 );
        // PINGREQ, sent and no more.
        k.mqtt._elapsed_ms = UINT32_MAX;
        CHECK( k.wait() == EBISU_MQTT_OK );
        CHECK( k.broker.received == bytes({ 0xc0, 0x00 }) );
        CHECK( k.status.waited_ms < 1000 );
    }

    SECTION("with a socket that can wait, the turns it waited") {
        k.broker.can_wait();
        CHECK( k.wait(250) == EBISU_MQTT_OK );
        CHECK( k.status.waited_ms == 250 );
    }

    SECTION("with a clock, by it") {
        uint64_t now_ms = 7000;
        k.broker.sys.ops.monotonic_ms = test_callbacks::mock_monotonic_ms;
        k.broker.sys.on_monotonic_ms = [&now_ms]() { return now_ms; };
        k.broker.sys.on_delay_ms = [&now_ms](uint32_t ms) { now_ms += ms + 3; };
        CHECK( k.wait(UINT32_MAX) == EBISU_MQTT_OK );
        CHECK( k.status.waited_ms == KMQTT_RECV_AGAIN_WAIT_MS + 3 );
    }

    SECTION("and nothing of an operation that doesn't wait") {
        CHECK( k.publish("t", "x", 0) == EBISU_MQTT_OK );
        CHECK( k.status.waited_ms == 0 );
    }
}

TEST_CASE( "kmqtt says DISCONNECT only on a connection the broker accepted" ) {
    Client k;
    k.connected();
    k.self()->ops->disconnect(k.self());
    CHECK( k.broker.received == bytes({ 0xe0, 0x00 }) );
    CHECK( k.broker.closed == 1 );
    // Closed already: nothing more.
    k.self()->ops->disconnect(k.self());
    CHECK( k.broker.closed == 1 );

    Client r;
    r.broker.to_send = bytes({ 0x20, 0x02, 0x00, 0x05 });
    REQUIRE( r.connect() == EBISU_MQTT_ERR_REFUSED );
    r.broker.received.clear();
    r.self()->ops->disconnect(r.self());
    CHECK( r.broker.received.empty() );
}

TEST_CASE( "kmqtt fills the status whatever an operation returns, or takes none" ) {
    Client k;
    CHECK( k.self()->ops->wait(k.self(), 10, &k.handled.handler, &k.status) == EBISU_MQTT_ERR_FAIL );
    CHECK( k.status.connack == -1 );
    CHECK( k.status.detail == 0 );
    CHECK( k.status.sock_error == EBISU_SOCK_ERROR_NONE );
    CHECK( k.status.sock_error_detail == 0 );
    k.broker.to_send = CONNACK_ACCEPTED;
    CHECK( k.self()->ops->connect(k.self(), &k.c, NULL) == EBISU_MQTT_OK );
}

TEST_CASE( "MQTT's remaining length, as kmqtt writes and reads it" ) {
    const std::pair<unsigned long, std::string> lengths[] = {
        { 0, bytes({ 0x00 }) },
        { 127, bytes({ 0x7f }) },
        { 128, bytes({ 0x80, 0x01 }) },
        { 16383, bytes({ 0xff, 0x7f }) },
        { 16384, bytes({ 0x80, 0x80, 0x01 }) },
        { 268435455UL, bytes({ 0xff, 0xff, 0xff, 0x7f }) },
    };
    for (const auto& l : lengths) {
        char buf[5];
        int n = _kmqtt_encode(buf, l.first);
        CHECK( std::string(buf, n) == l.second );
        unsigned long decoded = 1;
        CHECK( _kmqtt_decode(l.second.data(), &decoded) == (int)l.second.size() );
        CHECK( decoded == l.first );
    }
    unsigned long decoded = 0;
    // Five bytes, and a length written longer than it takes.
    CHECK( _kmqtt_decode(bytes({ 0x80, 0x80, 0x80, 0x80, 0x01 }).data(), &decoded) == -1 );
    CHECK( _kmqtt_decode(bytes({ 0x80, 0x00 }).data(), &decoded) == -1 );
}
/* vim:set ts=4 sts=4 sw=4 et fenc=UTF-8 ff=unix: */
