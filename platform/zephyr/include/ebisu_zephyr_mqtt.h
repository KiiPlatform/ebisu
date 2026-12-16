/**
 * @file ebisu_zephyr_mqtt.h
 * @brief An MQTT client over Zephyr's MQTT library, for kii's push task and
 * tio's handler in place of kmqtt.
 *
 * An ebisu_mqtt_t, as core's ebisu_mqtt.h describes, over Zephyr's MQTT
 * library, CONFIG_MQTT_LIB, which encodes and decodes MQTT 3.1 and 3.1.1, over
 * the port's connections: plain TCP, or TLS of an ebisu_zephyr_tls_t, which
 * check the broker's certificate as the configuration says, and try each of
 * the broker's addresses. The port is the MQTT library's custom transport, of
 * CONFIG_MQTT_LIB_CUSTOM_TRANSPORT, which CONFIG_EBISU_ZEPHYR_MQTT selects: an
 * application has no other custom transport of its own. Built with
 * CONFIG_EBISU_ZEPHYR_MQTT, which CONFIG_MQTT_LIB turns on.
 */
#ifndef EBISU_ZEPHYR_MQTT_H
#define EBISU_ZEPHYR_MQTT_H

#include <ebisu_log.h>
#include <ebisu_mqtt.h>
#include <ebisu_zephyr.h>

#include <zephyr/net/mqtt.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * \brief The most topic filters one subscribe takes.
 */
#define EBISU_ZEPHYR_MQTT_MAX_SUBSCRIPTIONS 8

/**
 * \brief An MQTT client over Zephyr's MQTT library.
 *
 * Its buffers are the application's: the MQTT library's own two, rx, which
 * holds each packet the broker sends but for a message's payload, and tx,
 * which holds each the client sends, but for a message's payload, CONNECT
 * with its identifier, user name, password and will; and the message buffer,
 * which holds a message received, its topic, terminated, and its payload. A
 * message longer than the message buffer is read and dropped, and goes to
 * on_dropped, acknowledged all the same at QoS 1. One whose topic is longer
 * than rx has room for ends the connection, as the MQTT library can't read
 * it, with EBISU_MQTT_ERR_RECV.
 *
 * A message received at QoS 1 is acknowledged once on_message returns, as
 * kmqtt does. Like libmosquitto, the client hands over a PUBACK of a message
 * it didn't send at QoS 1, as on_puback, where kmqtt ends the connection with
 * EBISU_MQTT_ERR_PROTOCOL: it doesn't keep the packet identifiers it sent.
 * EBISU_MQTT_ERR_PROTOCOL and EBISU_MQTT_ERR_MALFORMED say nothing more of
 * what the MQTT library refused: ebisu_mqtt_status_t::detail is 0 after them.
 *
 * connect, subscribe and wait wait for what they read for no longer than the
 * receive timeout, between one part of a packet and the next. send is bounded
 * by the send timeout, SO_SNDTIMEO. The keep-alive is the MQTT library's: wait
 * sends PINGREQ once the keep-alive has passed since the client last sent,
 * and fails with EBISU_MQTT_ERR_PING_TIMEOUT once the next is due with the
 * last unanswered.
 *
 * One client serves one connection at a time, from one thread at a time.
 * Initialize with ebisu_zephyr_mqtt_init().
 */
typedef struct ebisu_zephyr_mqtt_t {
    ebisu_mqtt_t base; /**< \brief What ebisu is given. */
    const ebisu_zephyr_tls_t* _tls; /**< \private */
    struct mqtt_client _client; /**< \private */
    uint8_t* _rx; /**< \private */
    size_t _rx_size; /**< \private */
    uint8_t* _tx; /**< \private */
    size_t _tx_size; /**< \private */
    char* _message; /**< \private */
    size_t _message_size; /**< \private */
    unsigned int _to_recv; /**< \private */
    unsigned int _to_send; /**< \private */
    unsigned int _to_connect; /**< \private */
    ebisu_logger_t* _logger; /**< \private */
    /** \private The connection, or -1. */
    int _socket;
    /** \private Whether the broker accepted CONNECT on it. */
    bool _connected;
    uint16_t _next_id; /**< \private */
    /** \private What the transport connects to, during connect. */
    const char* _host;
    uint16_t _port; /**< \private */
    bool _use_tls; /**< \private */
    /** \private What the operation under way is at, which the MQTT library's
     * events tell. */
    void* _at;
    /** \private CONNECT's user name, password and will, as the MQTT library
     * takes them. */
    struct mqtt_utf8 _username;
    struct mqtt_utf8 _password; /**< \private */
    struct mqtt_topic _will_topic; /**< \private */
    struct mqtt_utf8 _will_message; /**< \private */
} ebisu_zephyr_mqtt_t;

/**
 * \brief Sets the client up, without a connection, with receive and send
 * timeouts of 30 seconds, and connect timeouts of 30 seconds.
 *
 * \param [out] mqtt The client.
 * \param [in] tls The TLS configuration of connections over TLS, which has to
 * outlive the client, or NULL for none, which fails connect over TLS with
 * EBISU_MQTT_ERR_FAIL.
 * \param [in] rx The MQTT library's receive buffer, which has to outlive the
 * client: room for the longest topic of a message, and some 10 bytes more.
 * \param [in] rx_size Its size.
 * \param [in] tx The MQTT library's send buffer, which has to outlive the
 * client: room for CONNECT, of some 20 bytes and the client identifier, user
 * name, password and will's topic and message, and for each SUBSCRIBE and a
 * message's topic.
 * \param [in] tx_size Its size.
 * \param [in] message Where a message received is put, its topic, terminated,
 * and its payload, which has to outlive the client.
 * \param [in] message_size Its size.
 */
void ebisu_zephyr_mqtt_init(ebisu_zephyr_mqtt_t* mqtt, const ebisu_zephyr_tls_t* tls,
        uint8_t* rx, size_t rx_size, uint8_t* tx, size_t tx_size, char* message,
        size_t message_size);

/**
 * \brief Sets the client's timeouts, for the next connection.
 *
 * \param [out] mqtt The client.
 * \param [in] to_recv How long it waits for what it reads, in seconds, or 0
 * for as long as it takes: for CONNACK and SUBACK, and for the rest of a
 * packet partly received.
 * \param [in] to_send How long a send may block, in seconds, or 0 for as long
 * as it takes.
 * \param [in] to_connect How long connecting to each of the broker's addresses
 * may take, in seconds, or 0 for as long as TCP tries, over plain TCP: a TLS
 * socket of Zephyr's connects as ebisu_zephyr_tls_init_options() says.
 */
void ebisu_zephyr_mqtt_set_timeouts(ebisu_zephyr_mqtt_t* mqtt, unsigned int to_recv,
        unsigned int to_send, unsigned int to_connect);

/**
 * \brief Sets where the client's diagnostics go: why a connection, or what it
 * sent or received, failed, at EBISU_LOG_ERROR.
 *
 * \param [out] mqtt The client.
 * \param [in] logger The logger, which has to outlive the client, or NULL, as
 * the client starts, for nowhere.
 */
void ebisu_zephyr_mqtt_set_logger(ebisu_zephyr_mqtt_t* mqtt, ebisu_logger_t* logger);

#ifdef __cplusplus
}
#endif

#endif /* EBISU_ZEPHYR_MQTT_H */
/* vim:set ts=4 sts=4 sw=4 et fenc=UTF-8 ff=unix: */
