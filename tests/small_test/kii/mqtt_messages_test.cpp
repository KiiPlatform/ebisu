// The packets the MQTT task takes and those it refuses, and the messages it
// hands over and publishes.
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
    test_mqtt_ctx::MqttCtx mqtt_ctx;
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    mqtt_ctx.set_buff(mqtt_buff, sizeof(mqtt_buff));
    kii._keep_alive_interval = 300;
    // A receive timeout below the keep-alive, which kmqtt needs to connect.
    mqtt_ctx.set_to_recv(15);
    kii_set_system(&kii, test_callbacks::delay_only_system());
    mqtt_ctx.set_system(test_callbacks::delay_only_system());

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
    test_callbacks::PushCtx push_ctx;
    push_ctx.on_push = [&pushed, &pushed_qos, &sent_at_push, &sent](const kii_mqtt_message_t* message) {
        pushed.push_back(std::string(message->payload, message->payload_length));
        pushed_qos.push_back(message->qos);
        sent_at_push.push_back(sent);
    };
    kii_set_cb_mqtt_message(&kii, test_callbacks::cb_push, &push_ctx);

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
    test_mqtt_ctx::MqttCtx mqtt_ctx;
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    mqtt_ctx.set_buff(mqtt_buff, sizeof(mqtt_buff));
    // The task's waits, apart from kmqtt's, which has a system of its own.
    std::vector<uint32_t> delays;
    test_callbacks::SystemCtx sys;
    sys.ops.monotonic_ms = nullptr;
    sys.on_delay_ms = [&delays](uint32_t ms) { delays.push_back(ms); };
    kii_set_system(&kii, sys.system());
    mqtt_ctx.set_system(test_callbacks::delay_only_system());
    std::vector<std::string> pushed;
    test_callbacks::PushCtx push_ctx;
    push_ctx.on_push = [&pushed](const kii_mqtt_message_t* message) {
        pushed.push_back(std::string(message->payload, message->payload_length));
    };
    kii_set_cb_mqtt_message(&kii, test_callbacks::cb_push, &push_ctx);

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

TEST_CASE( "CONNACK, SUBACK and PINGRESP of another length are refused" ) {
    char mqtt_buff[256];
    kii_t kii;
    kii_init(&kii);
    test_mqtt_ctx::MqttCtx mqtt_ctx;
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    mqtt_ctx.set_buff(mqtt_buff, sizeof(mqtt_buff));
    kii_set_system(&kii, test_callbacks::delay_only_system());
    mqtt_ctx.set_system(test_callbacks::delay_only_system());
    kii._keep_alive_interval = 300;
    // A receive timeout below the keep-alive, which kmqtt needs to connect.
    mqtt_ctx.set_to_recv(15);

    std::vector<std::pair<kii_mqtt_event_t, uint32_t>> events;
    kii_set_cb_mqtt_event(&kii, [](kii_mqtt_event_t event, uint32_t detail, void* userdata) {
        ((std::vector<std::pair<kii_mqtt_event_t, uint32_t>>*)userdata)->emplace_back(event, detail);
    }, &events);

    size_t served = 0;

    int pushes = 0;
    test_callbacks::PushCtx push_ctx;
    push_ctx.on_push = [&pushes](const kii_mqtt_message_t*) { ++pushes; };
    kii_set_cb_mqtt_message(&kii, test_callbacks::cb_push, &push_ctx);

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
    test_mqtt_ctx::MqttCtx mqtt_ctx;
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    mqtt_ctx.set_buff(mqtt_buff, sizeof(mqtt_buff));
    kii_set_system(&kii, test_callbacks::delay_only_system());
    mqtt_ctx.set_system(test_callbacks::delay_only_system());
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
    test_callbacks::PushCtx push_ctx;
    push_ctx.on_push = [&pushed](const kii_mqtt_message_t* message) {
        pushed.emplace_back(message->payload, message->payload_length);
    };
    kii_set_cb_mqtt_message(&kii, test_callbacks::cb_push, &push_ctx);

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
    test_mqtt_ctx::MqttCtx mqtt_ctx;
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    mqtt_ctx.set_buff(mqtt_buff, sizeof(mqtt_buff));
    kii_set_system(&kii, test_callbacks::delay_only_system());
    mqtt_ctx.set_system(test_callbacks::delay_only_system());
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
    test_callbacks::PushCtx push_ctx;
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
    kii_set_cb_mqtt_message(&kii, test_callbacks::cb_push, &push_ctx);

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
    test_mqtt_ctx::MqttCtx mqtt_ctx;
    kii_set_mqtt(&kii, mqtt_ctx.mqtt());
    mqtt_ctx.set_buff(mqtt_buff, sizeof(mqtt_buff));
    strcpy(kii._author.author_id, "th.1");
    test_callbacks::PushCtx push_ctx;
    std::vector<std::string> pushed;
    push_ctx.on_push = [&pushed](const kii_mqtt_message_t* message) {
        pushed.push_back(std::string(message->payload, message->payload_length));
    };
    kii_set_cb_mqtt_message(&kii, test_callbacks::cb_push, &push_ctx);
    std::vector<std::pair<kii_mqtt_event_t, uint32_t>> events;
    kii_set_cb_mqtt_event(&kii, [](kii_mqtt_event_t event, uint32_t detail, void* userdata) {
        ((std::vector<std::pair<kii_mqtt_event_t, uint32_t>>*)userdata)->push_back(
                std::make_pair(event, detail));
    }, &events);

    // Held only around what the call and the task share: never twice, nor over
    // a socket operation.
    int held = 0;
    test_callbacks::LockCtx lock;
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
    test_callbacks::SystemCtx sys;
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
        test_callbacks::LoggerCtx log;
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
