/**
 * \file ebisu_mosquitto.h
 * An MQTT client over libmosquitto, for a platform that has it: an
 * ebisu_mqtt_t, as core's ebisu_mqtt.h describes, which kii's push task and
 * tio's handler take in place of kmqtt.
 *
 * libmosquitto fixes a client's identifier and whether it asks for a clean
 * session when it makes it, so the client makes a libmosquitto client of its
 * own for each connection, from what connect is given, and has the
 * application set it up for it: TLS with the CA set by
 * ebisu_mosquitto_mqtt_set_ca(), and whatever else with the callback set by
 * ebisu_mosquitto_mqtt_set_cb_set_up(). The application calls
 * mosquitto_lib_init() before it, as libmosquitto asks, and needs libmosquitto
 * 1.6 or later.
 *
 * Unlike kmqtt, libmosquitto acknowledges a message received at QoS 1 before
 * it hands it over, so one lost while the handler has it isn't sent again. It
 * also passes over a PUBACK of no message it sent, and a SUBACK of another
 * SUBSCRIBE, where kmqtt ends the connection with EBISU_MQTT_ERR_PROTOCOL, and
 * says nothing of a packet it refuses, so ebisu_mqtt_status_t::detail is 0
 * after EBISU_MQTT_ERR_PROTOCOL and EBISU_MQTT_ERR_MALFORMED. It refuses a
 * topic filter MQTT doesn't allow, with EBISU_MQTT_ERR_FAIL, which kmqtt
 * leaves to the broker.
 */
#ifndef EBISU_MOSQUITTO_H
#define EBISU_MOSQUITTO_H

#include <ebisu_mqtt.h>
#include <mosquitto.h>

#include <stdbool.h>
#include <stdint.h>

/* The library is compiled with hidden visibility, so what this header declares
   is exactly what a shared object built from it exports. */
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC visibility push(default)
#endif

#ifdef __cplusplus
extern "C"
{
#endif

/**
 * \brief Sets up the libmosquitto client made for a connection, before it
 * connects: what the application wants of it besides TLS's CA, such as a
 * proxy or socket options.
 *
 * \param [in] mosq The client.
 * \param [in] userdata The userdata given with it.
 * \return false to fail the connect with EBISU_MQTT_ERR_FAIL.
 */
typedef bool (*EBISU_MOSQUITTO_CB_SET_UP)(struct mosquitto* mosq, void* userdata);

/** \brief An MQTT client over libmosquitto. */
typedef struct ebisu_mosquitto_mqtt_t {
    /** \brief The client, as an ebisu_mqtt_t. */
    ebisu_mqtt_t base;

    struct mosquitto* _mosq; /**< \private */
    const char* _ca_file; /**< \private */
    const char* _ca_path; /**< \private */
    EBISU_MOSQUITTO_CB_SET_UP _set_up; /**< \private */
    void* _set_up_data; /**< \private */
    uint32_t _timeout_ms; /**< \private */

    /* What the operation under way waits for, and has. */
    const ebisu_mqtt_handler_t* _handler; /**< \private */
    bool _connected; /**< \private */
    bool _connacked; /**< \private */
    int _connack; /**< \private */
    bool _session_present; /**< \private */
    int _sub_mid; /**< \private */
    bool _subacked; /**< \private */
    /* Where SUBACK's codes go, how many it is to have, and how many it had. */
    uint8_t* _granted; /**< \private */
    int _granted_count; /**< \private */
    int _sub_qos_count; /**< \private */
    /* What came with no operation to give it to, for the next to have one. */
    void* _pending; /**< \private */
    int _disconnect_rc; /**< \private */
    bool _disconnected; /**< \private */
    /* The packet identifiers of messages sent at QoS 1 whose PUBACK hasn't
     * come, a bit each. */
    uint8_t _qos1[8192]; /**< \private */
} ebisu_mosquitto_mqtt_t;

/**
 * \brief Sets up a client with no CA, no set-up callback, and a timeout of 30
 * seconds.
 * \param [out] mqtt The client.
 */
void ebisu_mosquitto_mqtt_init(ebisu_mosquitto_mqtt_t* mqtt);

/**
 * \brief Frees the libmosquitto client of the last connection, if any,
 * disconnecting it first.
 * \param [in, out] mqtt The client.
 */
void ebisu_mosquitto_mqtt_destroy(ebisu_mosquitto_mqtt_t* mqtt);

/**
 * \brief Sets the CA certificates a connection over TLS verifies the broker
 * with, as mosquitto_tls_set() takes them: a file of them, a directory of them,
 * or both.
 *
 * Without either, a connect over TLS fails with EBISU_MQTT_ERR_FAIL, rather
 * than connect without it, as libmosquitto would.
 *
 * \param [out] mqtt The client.
 * \param [in] ca_file The file, or NULL. Kept as a pointer.
 * \param [in] ca_path The directory, or NULL. Kept as a pointer.
 */
void ebisu_mosquitto_mqtt_set_ca(ebisu_mosquitto_mqtt_t* mqtt, const char* ca_file,
        const char* ca_path);

/**
 * \brief Sets the callback that sets up each connection's libmosquitto client.
 * \param [out] mqtt The client.
 * \param [in] cb The callback, or NULL for none.
 * \param [in] userdata Given to it.
 */
void ebisu_mosquitto_mqtt_set_cb_set_up(ebisu_mosquitto_mqtt_t* mqtt,
        EBISU_MOSQUITTO_CB_SET_UP cb, void* userdata);

/**
 * \brief Sets how long connect waits for its connection and CONNACK, and
 * subscribe for SUBACK.
 *
 * connect's timeout counts from its call, and bounds all of it but looking the
 * host up, which libmosquitto does as long as the C library does: as
 * /etc/resolv.conf's timeout and attempts say, on Linux. Of the host's
 * addresses, it connects to the first one a connection to begins to: one whose
 * connection fails at once is passed over, as libmosquitto does, but not one
 * that refuses it later or doesn't answer.
 *
 * \param [out] mqtt The client.
 * \param [in] timeout_ms In milliseconds, above 0.
 */
void ebisu_mosquitto_mqtt_set_timeout(ebisu_mosquitto_mqtt_t* mqtt, uint32_t timeout_ms);

#ifdef __cplusplus
}
#endif

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC visibility pop
#endif

#endif /* EBISU_MOSQUITTO_H */
/* vim:set ts=4 sts=4 sw=4 et fenc=UTF-8 ff=unix: */
