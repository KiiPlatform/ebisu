#ifndef EBISU_TEST_MQTT_CTX_H
#define EBISU_TEST_MQTT_CTX_H

#include "kmqtt.h"
#include "test_callbacks.h"

#include <stddef.h>
#include <stdint.h>

namespace test_mqtt_ctx {

// A SockCtx with kmqtt on it, for what takes an ebisu_mqtt_t, such as kii's
// push task. kmqtt has the socket's receive timeout, 0 unless given, and the
// buffer and system a test sets. mqtt_ops is the MqttCtx's own copy of
// kmqtt's, so a test may leave one out.
struct MqttCtx : test_callbacks::SockCtx {
    kmqtt_t kmqtt;
    ebisu_mqtt_ops_t mqtt_ops;

    explicit MqttCtx(uint32_t to_recv_sec = 0) {
        kmqtt_init(&kmqtt);
        kmqtt_set_socket(&kmqtt, socket(), to_recv_sec);
        mqtt_ops = *kmqtt.base.ops;
        kmqtt.base.ops = &mqtt_ops;
    }
    MqttCtx(const MqttCtx&) = delete;
    MqttCtx& operator=(const MqttCtx&) = delete;

    void set_to_recv(uint32_t to_recv_sec) {
        kmqtt_set_socket(&kmqtt, socket(), to_recv_sec);
    }
    void set_buff(char* buff, size_t buff_size) {
        kmqtt_set_buff(&kmqtt, buff, buff_size);
    }
    void set_system(ebisu_system_t* system) {
        kmqtt_set_system(&kmqtt, system);
    }

    // kmqtt on this socket, as an MQTT client.
    ebisu_mqtt_t* mqtt() {
        return &kmqtt.base;
    }
};

// An MQTT client for a push task that is started but never runs: none of it
// is called.
inline ebisu_mqtt_t* unused_mqtt() {
    static MqttCtx ctx;
    return ctx.mqtt();
}

}

#endif
