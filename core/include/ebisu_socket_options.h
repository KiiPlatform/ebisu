/** \file ebisu_socket_options.h
 * What a socket of the platform's ports is set up with, the same for each
 * port's.
 *
 * Each port's socket has setters of its own, and an init call that takes these
 * options instead, such as ebisu_posix_tcp_socket_init_options(): code that sets
 * its sockets up from options names no port's setters, only its init call. A
 * TLS port's configuration, which its sockets share, takes TLS options so too,
 * as ebisu_openssl_tls_init_options() does. A field left 0 asks for nothing,
 * and the socket has the port's default for it, as without the setter. A port
 * that can't do what a field asks refuses the options, and names the field at
 * EBISU_LOG_ERROR to the options' logger, rather than connect without it: each
 * port's init call says what it refuses.
 *
 * The setup callback is for what the options don't have: it is given the
 * port's own objects, at fixed points of each connection, for the
 * application's code for that port to set.
 */
#ifndef EBISU_SOCKET_OPTIONS_H
#define EBISU_SOCKET_OPTIONS_H

#include "ebisu_clock.h"
#include "ebisu_log.h"
#include "ebisu_socket.h"
#include "ebisu_system.h"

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
    EBISU_SOCKET_STAGE_TCP,
    /** \brief The TLS connection is set up, over the TCP connection made, and
     * its handshake not yet started: once a connection.
     *
     * native is the TLS library's object for the connection, for the cipher
     * suites, the lowest version, ALPN and their like: an SSL* for OpenSSL, an
     * mbedtls_ssl_context* for mbedTLS, an ssl_context* for PolarSSL. The port
     * has set it up already, with what it checks of the server's certificate
     * and the name it sends: those are the port's to keep.
     *
     * Schannel has no context before its handshake: native is the
     * CredHandle* the handshake is made with, the credentials every socket of
     * the port's shares. The callback may put credentials of its own there,
     * such as with other protocol versions or cipher suites, which have to
     * outlive the connection, and which the socket doesn't free.
     *
     * address is NULL. */
    EBISU_SOCKET_STAGE_TLS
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

/** \brief Whether a TLS configuration's connections resume sessions. See
 * ebisu_tls_options_t::resumption. */
typedef enum ebisu_tls_resumption_t {
    /** \brief As the port does without asking: OpenSSL's for an hour, Schannel's
     * as Windows has it, and mbedTLS's and PolarSSL's not at all. */
    EBISU_TLS_RESUMPTION_DEFAULT,
    /** \brief None: each connection makes a full handshake, which checks the
     * server's certificate. */
    EBISU_TLS_RESUMPTION_OFF,
    /** \brief A connection offers the server the session of the last one to
     * the same host and port, for session_lifetime after the full handshake
     * that checked the server's certificate. */
    EBISU_TLS_RESUMPTION_ON
} ebisu_tls_resumption_t;

/**
 * \brief What a TLS configuration is set up with, which the sockets made with
 * it share: how the server's certificate is checked, and against what, session
 * resumption, the clock and the handshake's time.
 *
 * As ebisu_openssl_tls_init_options() takes them, and its sockets made with
 * ebisu_openssl_socket_init_options(), which takes their own
 * ebisu_socket_options_t too. Clear it with ebisu_tls_options_init(), then set
 * what is wanted.
 */
typedef struct ebisu_tls_options_t {
    /** \brief How the server's certificate is checked: in full, as when 0.
     * See ebisu_tls_verify_t. */
    ebisu_tls_verify_t verify;
    /** \brief With EBISU_TLS_VERIFY_PIN, the EBISU_TLS_PIN_SIZE bytes of the
     * pin, which are copied; otherwise NULL. */
    const unsigned char* pin;
    /** \brief The CA certificates the server's has to chain to, in memory:
     * PEM, one or more, with the terminating NUL counted in ca_size, or one in
     * DER. NULL for ca_file's, or without either, for the system's, where the
     * port has them. Read as the configuration is set up. */
    const unsigned char* ca;
    /** \brief The size of ca, in bytes. */
    size_t ca_size;
    /** \brief A file of PEM CA certificates the server's has to chain to, or
     * NULL. Not with ca. Read as the configuration is set up. */
    const char* ca_file;
    /** \brief Whether connections resume sessions. */
    ebisu_tls_resumption_t resumption;
    /** \brief With EBISU_TLS_RESUMPTION_ON, how long, in seconds, a session
     * is offered after the full handshake that checked the server's
     * certificate, however often it is resumed meanwhile; 0 for an hour. */
    unsigned int session_lifetime;
    /** \brief The clock the server's certificate is checked at the time of,
     * which has to outlive the configuration, or NULL for the system's time.
     * See ebisu_clock_t. */
    ebisu_clock_t* clock;
    /** \brief How long the TLS handshake may take, in seconds, once the TCP
     * connection is made, or 0 for the port's default: the connect timeout's
     * for OpenSSL and Schannel, and for mbedTLS and PolarSSL none but each
     * wait's, the receive timeout of the socket under them. */
    unsigned int to_handshake;
    /** \brief The system whose monotonic_ms times the handshake and the
     * sessions, which has to outlive the configuration, or NULL: for the ports
     * that time them themselves, mbedTLS's and PolarSSL's, which refuse
     * to_handshake and EBISU_TLS_RESUMPTION_ON without one. */
    ebisu_system_t* system;
    /** \brief Where a refused option is said, which has to outlive the call,
     * or NULL for nowhere. The sockets have their own, in their
     * ebisu_socket_options_t. */
    ebisu_logger_t* logger;
} ebisu_tls_options_t;

/**
 * \brief Clears TLS options: every field asks for nothing, and the
 * configuration has the port's defaults.
 *
 * \param [out] options The options.
 */
void ebisu_tls_options_init(ebisu_tls_options_t* options);

#ifdef __cplusplus
}
#endif

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC visibility pop
#endif

#endif /* EBISU_SOCKET_OPTIONS_H */
/* vim:set ts=4 sts=4 sw=4 et fenc=UTF-8 ff=unix: */
