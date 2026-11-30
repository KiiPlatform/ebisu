/**
 * \file kmqtt.h
 * A compact MQTT 3.1 and 3.1.1 client for resource-limited devices.
 *
 * kmqtt is an ebisu_mqtt_t, the MQTT client core's ebisu_mqtt.h describes,
 * over an ebisu_socket_t, with no task and no allocation of its own: it builds
 * what it sends, and reads each message into, a buffer of the application's.
 * kii's push task drives one.
 */
#ifndef KMQTT_H
#define KMQTT_H

#ifdef __cplusplus
extern "C"
{
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <ebisu_log.h>
#include <ebisu_mqtt.h>
#include <ebisu_socket.h>
#include <ebisu_system.h>
/* The library is compiled with hidden visibility, so what this header declares
   is exactly what the shared object exports. */
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC visibility push(default)
#endif

/**
 * \brief How long kmqtt waits, in milliseconds, before it receives again
 * after a receive that waited for nothing: one whose timeout ran out, or that
 * returned EBISU_SOCK_AGAIN, as in non-blocking mode. With the system's
 * delay_ms, so that a socket that returns at once isn't asked over and over.
 * A wait asked to last less waits that long instead.
 */
#ifndef KMQTT_RECV_AGAIN_WAIT_MS
#define KMQTT_RECV_AGAIN_WAIT_MS 1000
#endif

/**
 * \brief kmqtt object.
 *
 * Its members are kmqtt's own: set it up with kmqtt_init(kmqtt_t*), and with
 * the setters below, and give its base, an ebisu_mqtt_t, to what drives it.
 */
typedef struct kmqtt_t {
    /** \brief kmqtt as an ebisu_mqtt_t. */
    ebisu_mqtt_t base;

    ebisu_socket_t* _socket; /**< \private */
    /* The socket's receive timeout, in seconds, or 0 for none. */
    uint32_t _to_recv_sec; /**< \private */
    ebisu_system_t* _system; /**< \private */
    ebisu_logger_t* _logger; /**< \private */
    char* _buff; /**< \private */
    size_t _buff_size; /**< \private */

    /* From a connect that succeeded until the socket is closed. */
    bool _sock_connected; /**< \private */
    /* From a CONNACK that accepted until the connection is closed. */
    bool _mqtt_connected; /**< \private */
    /* What the connection was made with. */
    ebisu_mqtt_version_t _version; /**< \private */
    bool _clean_session; /**< \private */
    uint16_t _keep_alive_sec; /**< \private */

    /* The time since the last packet that counts for the keep-alive, in
     * milliseconds, as estimated by adding up the waits and receive timeouts,
     * for a system without a monotonic clock. */
    uint32_t _elapsed_ms; /**< \private */
    /* When that time started, by the system's monotonic clock. */
    uint64_t _elapsed_since_ms; /**< \private */
    /* Whether the PINGRESP of the last PINGREQ has come. */
    bool _pingresp_received; /**< \private */
    /* Whether kmqtt received once more for it, with the next PINGREQ due, on
     * a socket that can't tell whether something has come. */
    bool _pingresp_sought; /**< \private */
    /* What the wait under way has added to that time, as its status gives it
     * without a clock. */
    uint32_t _waited_ms; /**< \private */

    /* The packet identifier given last, to a SUBSCRIBE or a PUBLISH. */
    uint16_t _last_id; /**< \private */
    /* The first and last packet identifiers of messages sent at QoS 1 on this
     * connection whose PUBACK may still come, or 0 for none. */
    uint16_t _unacked_first; /**< \private */
    uint16_t _unacked_last; /**< \private */
} kmqtt_t;

/**
 * \brief Sets up a kmqtt_t, with no socket, buffer, system or logger.
 * \param [out] mqtt The client.
 */
void kmqtt_init(kmqtt_t* mqtt);

/**
 * \brief Sets the socket the connection is made on.
 *
 * It must be blocking, with a send timeout and a receive timeout: kmqtt sends
 * PINGREQ between receives that run into it, early enough for the keep-alive.
 * So with a keep-alive, the receive timeout has to be above 0 and below it:
 * connect fails with EBISU_MQTT_ERR_FAIL otherwise. A socket with recv_wait
 * lets wait return within its timeout, rather than once a receive does, and
 * kmqtt send PINGREQ at the keep-alive, rather than a receive timeout before
 * it, as long as the receive timeout is no longer than half the keep-alive,
 * the grace a broker gives a client, which a receive of a packet that has
 * started to arrive may still last.
 *
 * Its recv returns EBISU_SOCK_FAIL when the receive timeout runs out with
 * nothing received, and EBISU_SOCK_OK with 0 bytes at the end of the stream,
 * which is the broker closing the connection. While kmqtt waits for a packet,
 * an EBISU_SOCK_FAIL comes routinely from the timeout on an idle connection,
 * and also from a lost connection: only the socket can tell which, so kmqtt
 * asks its recv_timed_out. If that returns false, the connection is lost. If
 * the socket has none, every such EBISU_SOCK_FAIL is taken for a timeout, and
 * a lost connection is noticed only when a PINGREQ can't be sent or goes
 * unanswered, so with a keep-alive of 0 not at all. A receive that fails
 * partway through a packet, or while kmqtt waits for CONNACK or SUBACK, loses
 * the connection whatever the cause.
 *
 * \param [out] mqtt The client.
 * \param [in] socket The socket, which has to outlive the connection.
 * \param [in] to_recv_sec Its receive timeout, in seconds, or 0 for none.
 */
void kmqtt_set_socket(kmqtt_t* mqtt, ebisu_socket_t* socket, uint32_t to_recv_sec);

/**
 * \brief Sets the buffer what is sent is built in, and each message received
 * read into.
 *
 * It holds CONNECT, with its credentials and will, and SUBSCRIBE whole, and
 * a message received whole after its fixed header, topic and all: a longer
 * one is dropped. A PUBLISH sent goes through it a buffer at a time, so it
 * needn't fit. kmqtt clears what it held of CONNECT once sent.
 *
 * \param [out] mqtt The client.
 * \param [in] buff The buffer, which has to outlive the connection.
 * \param [in] buff_size Its size.
 */
void kmqtt_set_buff(kmqtt_t* mqtt, char* buff, size_t buff_size);

/**
 * \brief Sets the system: its monotonic_ms times the keep-alive, and its
 * delay_ms the waits after a receive that waited for nothing.
 *
 * Without a monotonic_ms, the time is estimated by adding up the receive
 * timeouts and waits, which misses the time spent in the handler's callbacks.
 *
 * \param [out] mqtt The client.
 * \param [in] system The system, or NULL.
 */
void kmqtt_set_system(kmqtt_t* mqtt, ebisu_system_t* system);

/**
 * \brief Sets where kmqtt logs what it does: at EBISU_LOG_DEBUG, each packet
 * it sends and receives, by its type, with nothing of its payload, nor of
 * CONNECT's credentials.
 *
 * \param [out] mqtt The client.
 * \param [in] logger The logger, or NULL for none.
 */
void kmqtt_set_logger(kmqtt_t* mqtt, ebisu_logger_t* logger);

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC visibility pop
#endif

#ifdef __cplusplus
}
#endif

#endif /* KMQTT_H */
/* vim:set ts=4 sts=4 sw=4 et fenc=UTF-8 ff=unix: */
