/**
 * @file ebisu_mqtt.h
 * @brief An MQTT client: what holds a connection to a broker for whatever is
 * written against it.
 *
 * A client is an object, as ebisu_object.h describes, whose operations are
 * all called from one task, one at a time: connect, subscribe, publish, wait
 * and disconnect. It has no task of its own. Between two operations it does
 * nothing, so the caller calls wait often enough, within the keep-alive, for
 * the client to keep the connection alive. What is the client's own, such as
 * its socket, its buffer or a log, is set on it by the application. kii's push
 * task drives one: kmqtt's, or another.
 */
#ifndef EBISU_MQTT_H
#define EBISU_MQTT_H

#include "ebisu_object.h"
#include "ebisu_socket.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The library is compiled with hidden visibility, so what this header declares
   is exactly what the shared object exports. */
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC visibility push(default)
#endif

#ifdef __cplusplus
extern "C" {
#endif

/** \brief How an operation ended. Every code but EBISU_MQTT_OK,
 * EBISU_MQTT_ERR_FAIL and EBISU_MQTT_ERR_TOO_LARGE_DATA leaves the client
 * without a connection: it has closed the one it had. */
typedef enum ebisu_mqtt_code_t {
    /** \brief It did what it does. */
    EBISU_MQTT_OK,
    /** \brief Nothing was done: an argument MQTT can't carry, a client that
     * isn't set up for it, or one that isn't connected, or is already. */
    EBISU_MQTT_ERR_FAIL,
    /** \brief Nothing was sent: what was to be is longer than the client
     * has room for. */
    EBISU_MQTT_ERR_TOO_LARGE_DATA,
    /** \brief No connection was made. ebisu_mqtt_status_t::sock_error says
     * why, if the client can tell. */
    EBISU_MQTT_ERR_CONNECT,
    /** \brief The broker refused CONNECT. ebisu_mqtt_status_t::connack is
     * its return code, 1 to 5. */
    EBISU_MQTT_ERR_REFUSED,
    /** \brief Sending failed. */
    EBISU_MQTT_ERR_SEND,
    /** \brief Receiving failed, or ended partway through a packet. */
    EBISU_MQTT_ERR_RECV,
    /** \brief The broker closed the connection. */
    EBISU_MQTT_ERR_CLOSED,
    /** \brief A PINGREQ was still unanswered when the next was due. */
    EBISU_MQTT_ERR_PING_TIMEOUT,
    /** \brief The broker sent what MQTT doesn't let it, or not where it
     * came, such as a PUBACK of no message the client sent at QoS 1.
     * ebisu_mqtt_status_t::detail is the packet's first byte, its type and
     * flags. */
    EBISU_MQTT_ERR_PROTOCOL,
    /** \brief A message whose topic or packet identifier MQTT doesn't allow,
     * or doesn't fit in it. ebisu_mqtt_status_t::detail is its length after
     * its fixed header. */
    EBISU_MQTT_ERR_MALFORMED,
    /** \brief The client couldn't allocate what it needed. */
    EBISU_MQTT_ERR_ALLOCATION
} ebisu_mqtt_code_t;

/** \brief MQTT's versions, by the protocol level CONNECT gives them. */
typedef enum ebisu_mqtt_version_t {
    /** \brief MQTT 3.1, "MQIsdp". */
    EBISU_MQTT_VERSION_3_1 = 3,
    /** \brief MQTT 3.1.1. */
    EBISU_MQTT_VERSION_3_1_1 = 4
} ebisu_mqtt_version_t;

/** \brief A message, published or received. */
typedef struct ebisu_mqtt_message_t {
    /** \brief The topic, terminated, in UTF-8, without wildcards. */
    const char* topic;
    /** \brief Its length in bytes, without the terminator. */
    size_t topic_length;
    /** \brief The payload, which may hold any byte. */
    const char* payload;
    /** \brief Its length in bytes, which may be 0. */
    size_t payload_length;
    /** \brief 0 or 1. */
    uint8_t qos;
    /** \brief Whether the broker keeps it for the topic, or sent it as the
     * one it kept. */
    bool retain;
    /** \brief Whether it was sent before: by the broker, for one received,
     * and for one published, by the caller sending it again at QoS 1. */
    bool dup;
    /** \brief Its packet identifier at QoS 1, or 0. A message published at
     * QoS 1 with 0 is given one by the client; one sent again keeps the one
     * it had. */
    uint16_t packet_id;
} ebisu_mqtt_message_t;

/** \brief What CONNECT carries. What it points to stays as it is until
 * connect returns. */
typedef struct ebisu_mqtt_connect_t {
    /** \brief The broker's host, terminated. */
    const char* host;
    /** \brief The broker's port. */
    uint16_t port;
    /** \brief Whether the connection is over TLS. */
    bool tls;
    /** \brief The version CONNECT is in. */
    ebisu_mqtt_version_t version;
    /** \brief The client identifier, terminated. */
    const char* client_id;
    /** \brief The user name, terminated, or NULL for none. */
    const char* username;
    /** \brief The password, terminated, or NULL for none. */
    const char* password;
    /** \brief The keep-alive, in seconds, or 0 for none. */
    uint16_t keep_alive_sec;
    /** \brief Whether the broker drops what it kept of the client's last
     * session. */
    bool clean_session;
    /** \brief The will, published by the broker should the client be lost,
     * or NULL: its topic, payload, QoS and retain. */
    const ebisu_mqtt_message_t* will;
} ebisu_mqtt_connect_t;

/** \brief A topic filter to subscribe to, with the QoS asked for. */
typedef struct ebisu_mqtt_subscription_t {
    /** \brief The topic filter, terminated, in UTF-8, wildcards and all. */
    const char* topic;
    /** \brief The QoS asked for, 0 or 1. */
    uint8_t qos;
} ebisu_mqtt_subscription_t;

/** \brief What the client calls with what the broker sends. */
typedef struct ebisu_mqtt_handler_t {
    /** \brief A message the broker sent. The client acknowledges one at QoS
     * 1, once this returns where it can, so that one lost on its way is sent
     * again, as kmqtt does: libmosquitto's client acknowledges it before.
     * What it points to is good until this returns. Required. */
    void (*on_message)(const ebisu_mqtt_message_t* message, void* userdata);
    /** \brief The broker acknowledged the message sent at QoS 1 with
     * packet_id, on this connection. Required. */
    void (*on_puback)(uint16_t packet_id, void* userdata);
    /** \brief A message the client dropped, being longer than it has room
     * for, of length bytes after its fixed header. One at QoS 1 is
     * acknowledged all the same, as it would never fit. Optional. */
    void (*on_dropped)(size_t length, void* userdata);
    /** \brief Given to each callback. */
    void* userdata;
} ebisu_mqtt_handler_t;

/** \brief What the client says of an operation, whatever it returned. */
typedef struct ebisu_mqtt_status_t {
    /** \brief connect: CONNACK's return code, 0 when accepted, or -1 for
     * none. */
    int connack;
    /** \brief connect: CONNACK's Session Present. */
    bool session_present;
    /** \brief After EBISU_MQTT_ERR_PROTOCOL or EBISU_MQTT_ERR_MALFORMED, as
     * they say, or 0. */
    uint32_t detail;
    /** \brief After EBISU_MQTT_ERR_CONNECT, EBISU_MQTT_ERR_SEND or
     * EBISU_MQTT_ERR_RECV, why, as ebisu_socket_ops_t::last_error tells it,
     * or EBISU_SOCK_ERROR_NONE if the client can't tell. */
    ebisu_sock_error_t sock_error;
    /** \brief More of it, as each ebisu_sock_error_t says, or 0. */
    long sock_error_detail;
    /** \brief wait: how long it waited, in milliseconds, by a clock, or as
     * the client estimates it, as from its receive timeouts; otherwise 0. For
     * a caller without a clock of its own, which may have asked for less than
     * the client could wait. */
    uint32_t waited_ms;
} ebisu_mqtt_status_t;

/**
 * \brief Whether a topic name is one a message can be published on, as MQTT
 * 3.1.1 has it: at least a character long, without the wildcards a topic
 * filter may have, and well-formed UTF-8 without U+0000 (sections 1.5.3, 3.3.2
 * and 4.7).
 *
 * \param [in] topic The topic name, not terminated.
 * \param [in] length Its length in bytes.
 */
bool ebisu_mqtt_is_topic_name(const char* topic, size_t length);

/** \brief An MQTT client. See struct ebisu_mqtt_t. */
typedef struct ebisu_mqtt_t ebisu_mqtt_t;

/** \brief What an MQTT client does. Each operation fills *out_status, if it
 * isn't NULL, whatever it returns. */
typedef struct ebisu_mqtt_ops_t {
    /**
     * \brief Connects, sends CONNECT, and waits for CONNACK.
     *
     * \return EBISU_MQTT_OK once the broker accepted it. Messages it may send
     * at once, for a session it kept, are received by subscribe or wait.
     */
    ebisu_mqtt_code_t (*connect)(ebisu_mqtt_t* self, const ebisu_mqtt_connect_t* connect,
            ebisu_mqtt_status_t* out_status);
    /**
     * \brief Subscribes to count topic filters, in one SUBSCRIBE where the
     * client can, and waits for its SUBACK: libmosquitto's client sends one
     * for each filter when they aren't all at the same QoS.
     *
     * \param [out] out_granted count bytes, which get SUBACK's return code
     * for each filter, in order: the QoS granted, which is no higher than the
     * one asked for, or 0x80 for one refused.
     * \return EBISU_MQTT_OK once SUBACK came, whatever it says of each
     * filter. Messages that come before it are handed to handler.
     */
    ebisu_mqtt_code_t (*subscribe)(ebisu_mqtt_t* self,
            const ebisu_mqtt_subscription_t* subscriptions, size_t count,
            const ebisu_mqtt_handler_t* handler, uint8_t* out_granted,
            ebisu_mqtt_status_t* out_status);
    /**
     * \brief Sends a message, at QoS 0 or 1.
     *
     * It doesn't wait for QoS 1's PUBACK, which wait hands to on_puback.
     *
     * \param [out] out_packet_id The packet identifier it went with at QoS 1,
     * the one it had or one the client gave it, or 0. Given too when sending
     * it failed, as part of it may have reached the broker: sent again, with
     * DUP, it carries the same. May be NULL.
     */
    ebisu_mqtt_code_t (*publish)(ebisu_mqtt_t* self, const ebisu_mqtt_message_t* message,
            uint16_t* out_packet_id, ebisu_mqtt_status_t* out_status);
    /**
     * \brief Receives what comes, handing it to handler, and keeps the
     * connection alive: it sends PINGREQ as the keep-alive asks.
     *
     * It returns EBISU_MQTT_OK once timeout_ms has run out, or after a
     * packet, so that the caller can send what it has to. A client that
     * can't wait less than its socket's receive timeout waits that long.
     */
    ebisu_mqtt_code_t (*wait)(ebisu_mqtt_t* self, uint32_t timeout_ms,
            const ebisu_mqtt_handler_t* handler, ebisu_mqtt_status_t* out_status);
    /**
     * \brief Sends DISCONNECT, if the broker accepted CONNECT, and closes the
     * connection, if one is open.
     */
    void (*disconnect)(ebisu_mqtt_t* self);
} ebisu_mqtt_ops_t;

/** \brief An MQTT client.
 *
 * Embed it in the struct holding the client's state, as ebisu_object.h
 * shows.
 */
struct ebisu_mqtt_t {
    const ebisu_mqtt_ops_t* ops; /**< \brief What the client does. */
};

#ifdef __cplusplus
}
#endif

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC visibility pop
#endif

#endif /* EBISU_MQTT_H */
/* vim:set ts=4 sts=4 sw=4 et fenc=UTF-8 ff=unix: */
