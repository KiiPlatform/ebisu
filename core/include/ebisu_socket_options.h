/** \file ebisu_socket_options.h
 * What a socket of the platform's ports is set up with, the same for each
 * port's.
 *
 * Each port's socket has setters of its own, and an init call that takes these
 * options instead, such as ebisu_posix_tcp_socket_init_options(): code that sets
 * its sockets up from options names no port's setters, only its init call. A
 * field left 0 asks for nothing, and the socket has the port's default for it,
 * as without the setter. A port that can't do what a field asks refuses the
 * options, and names the field at EBISU_LOG_ERROR to the options' logger,
 * rather than connect without it: each port's init call says what it refuses.
 *
 * The setup callback is for what the options don't have: it is given the
 * port's own objects, at fixed points of each connection, for the
 * application's code for that port to set.
 */
#ifndef EBISU_SOCKET_OPTIONS_H
#define EBISU_SOCKET_OPTIONS_H

#include "ebisu_log.h"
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

/** \brief Where a connection is when the setup callback is called. See
 * ebisu_socket_setup_t. */
typedef enum ebisu_socket_stage_t {
    /** \brief The TCP socket is made, and not yet connected: for each of the
     * host's addresses the port tries, before connecting to it.
     *
     * native points to the socket, an int on POSIX and lwIP, a SOCKET on
     * Windows, a Socket_t on FreeRTOS-Plus-TCP, for setsockopt() and its
     * like: an interface or a source address to bind to, a mark, a type of
     * service. address is the address it is to connect to, the port's struct
     * sockaddr, a struct freertos_sockaddr on FreeRTOS-Plus-TCP, whose family
     * says which of IPv4's and IPv6's options apply. The port sets its own
     * options once connected: its timeouts, keepalive and TCP_NODELAY, over
     * any of the same the callback set. */
    EBISU_SOCKET_STAGE_TCP
} ebisu_socket_stage_t;

/** \brief What the setup callback is given. See ebisu_socket_setup_t. */
typedef struct ebisu_socket_setup_info_t {
    /** \brief Where the connection is, which says what native is. */
    ebisu_socket_stage_t stage;
    /** \brief The host connected to, as connect was given it. */
    const char* host;
    /** \brief The port connected to. */
    uint16_t port;
    /** \brief The port's own object, as the stage says: the application's
     * code for that port casts it. */
    void* native;
    /** \brief The address connected to, as the stage says, or NULL. */
    const void* address;
    /** \brief The size of address, in bytes. */
    size_t address_size;
} ebisu_socket_setup_info_t;

/**
 * \brief Sets a connection up, at a stage, with what the options don't have.
 *
 * Called from the task that connects, within connect. The objects info points
 * to last for the call: native's object is the port's, to set, not to close or
 * keep.
 *
 * \param [in] info The stage, the host, and the port's object.
 * \param [in] userdata What the options' setup_userdata is.
 * \return true to go on connecting, or false for connect to fail, with
 * EBISU_SOCK_ERROR_SETUP, without trying the host's other addresses.
 */
typedef bool (*ebisu_socket_setup_t)(const ebisu_socket_setup_info_t* info, void* userdata);

/**
 * \brief What a socket is set up with: its timeouts, its TCP options, its
 * logger and its setup.
 *
 * For a socket of plain TCP, as ebisu_posix_tcp_socket_init_options() takes
 * them. Clear it with ebisu_socket_options_init(), then set what is wanted.
 */
typedef struct ebisu_socket_options_t {
    /** \brief Receive timeout in seconds, or 0 for none. For MQTT, the one
     * given to kmqtt_set_socket() with the socket. */
    unsigned int to_recv;
    /** \brief Send timeout in seconds, or 0 for none. */
    unsigned int to_send;
    /** \brief How long connecting may take, in seconds: looking the host up,
     * where the port bounds that, and each attempt to connect to one of its
     * addresses. 0 for to_send's, as the ports have it without their
     * set_connect_timeout(). */
    unsigned int to_connect;
    /** \brief Seconds a connection is idle before TCP's first keepalive
     * probe, or 0 for no keepalive. See ebisu_posix_tcp_socket_set_keepalive()
     * for what keepalive does. */
    unsigned int keepalive_idle;
    /** \brief Seconds between keepalive probes, or 0 for the system's. */
    unsigned int keepalive_interval;
    /** \brief Probes unanswered before the connection is given up, or 0 for
     * the system's. */
    unsigned int keepalive_count;
    /** \brief Whether what is sent goes at once, with TCP_NODELAY. */
    bool nodelay;
    /** \brief Where the socket's diagnostics go, which has to outlive it, or
     * NULL for nowhere. A refused option is said here too. */
    ebisu_logger_t* logger;
    /** \brief Called at each stage of each connection, or NULL for none. */
    ebisu_socket_setup_t setup;
    /** \brief What setup is given. */
    void* setup_userdata;
} ebisu_socket_options_t;

/**
 * \brief Clears socket options: every field asks for nothing, and the socket
 * has the port's defaults.
 *
 * \param [out] options The options.
 */
void ebisu_socket_options_init(ebisu_socket_options_t* options);

#ifdef __cplusplus
}
#endif

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC visibility pop
#endif

#endif /* EBISU_SOCKET_OPTIONS_H */
/* vim:set ts=4 sts=4 sw=4 et fenc=UTF-8 ff=unix: */
