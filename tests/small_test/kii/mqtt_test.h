// What the kii MQTT suites share: packets as a broker sends them, and the
// sockets that serve them to the MQTT task.
#ifndef EBISU_KII_MQTT_TEST_H
#define EBISU_KII_MQTT_TEST_H

#include "catch_amalgamated.hpp"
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

// A QoS 0 PUBLISH as the broker sends it: the fixed header, then the topic
// length, the topic and the payload, with no packet identifier.
inline std::string publish_packet(const std::string& topic, const std::string& payload)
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
inline std::string publish_qos1_packet(const std::string& topic, uint16_t id,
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
inline void serve_stream(test_callbacks::SockCtx& ctx, const std::string& data, size_t& served)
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

// Bytes as written, NULs included.
inline std::string bytes(std::initializer_list<int> values)
{
    std::string out;
    for (int v : values) {
        out += (char)v;
    }
    return out;
}

// A read of a script for serve_reads(): the length it is asked for, 0 for any,
// and what it gives; or a code other than EBISU_SOCK_OK, which it returns
// with nothing, again and again, as a socket that has nothing to give does.
struct Read {
    size_t asked;
    std::string data;
    ebisu_sock_code_t code;
    Read(size_t asked_, std::string data_) : asked(asked_), data(std::move(data_)), code(EBISU_SOCK_OK) {}
    Read(ebisu_sock_code_t code_) : asked(0), code(code_) {}
};

// Serves recv as script has it, read after read, and counts in *reads the
// reads that gave something. A read past the script's end fails the test.
inline void serve_reads(test_callbacks::SockCtx& ctx, std::vector<Read> script, int* reads)
{
    *reads = 0;
    ctx.on_recv = [script, reads](void*, char* buffer, size_t length_to_read, size_t* out_actual_length) {
        REQUIRE( (size_t)*reads < script.size() );
        const Read& read = script[*reads];
        if (read.code != EBISU_SOCK_OK) {
            return read.code;
        }
        if (read.asked != 0) {
            REQUIRE( length_to_read == read.asked );
        }
        *out_actual_length = read.data.copy(buffer, length_to_read);
        ++*reads;
        return EBISU_SOCK_OK;
    };
}


// Serves data, then reports the end of the stream as ebisu_socket.h
// has a callback report that the peer closed the connection: EBISU_SOCK_OK with
// 0 bytes. A reader that does not stop there gets EBISU_SOCK_FAIL from the
// 100th call on, so that it fails the test's count of calls instead of
// hanging the test.
inline void recv_then_end_of_stream(test_callbacks::SockCtx& ctx, const std::string& data, int& call_recv)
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
inline std::string publish_header(size_t length)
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
inline void serve_header_then(test_callbacks::SockCtx& ctx, const std::string& header,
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
inline void set_endpoint(mqtt_state_t* state)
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
inline void socket_defaults(test_callbacks::SockCtx& ctx)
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
inline void ready_to_connect(mqtt_state_t* state, test_callbacks::SockCtx& ctx)
{
    set_endpoint(state);
    socket_defaults(ctx);
    state->info.task_state = KII_MQTT_ST_SOCK_CONNECT;
}

// The kmqtt given to kii_set_mqtt(), as every test here gives.
inline kmqtt_t* kmqtt_of(kii_t* kii)
{
    return EBISU_CONTAINER_OF(kii->_mqtt, kmqtt_t, base);
}

// As the MQTT client's connect leaves it once the broker accepted CONNECT,
// for a test that starts there without the exchange, in task_state:
// RECV_SUBACK to subscribe, RECV_READY to wait.
inline void as_connected(mqtt_state_t* state, test_callbacks::SockCtx& ctx,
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
inline void serve_bytes(test_callbacks::SockCtx& ctx, const std::string& data)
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
inline void connect_accepted(mqtt_state_t* state, test_callbacks::SockCtx& ctx)
{
    ready_to_connect(state, ctx);
    serve_bytes(ctx, connack_accepted);
    _mqtt_state_sock_connect(state);
}

#endif // EBISU_KII_MQTT_TEST_H
