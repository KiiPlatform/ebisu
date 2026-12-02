/** \file ebisu_socket.h
 * A socket: a connection to a server over TCP, plain or over TLS.
 *
 * khc and kmqtt connect through one, and so can an application, for a protocol
 * of its own: each of the platform's sockets is an ebisu_socket_t, whose
 * operations anyone may call, in the order a connection takes: connect, then
 * send and recv as the protocol has it, then close. The platform's ports have
 * sockets of plain TCP, POSIX's, Win32's, lwIP's and FreeRTOS-Plus-TCP's, and
 * over TLS, OpenSSL's, mbedTLS's, PolarSSL's and Schannel's. They don't depend
 * on khc or kmqtt: an application that gives kii and tio HTTP and MQTT clients
 * of other libraries can still connect its own sockets through them.
 */
#ifndef EBISU_SOCKET_H
#define EBISU_SOCKET_H

#include "ebisu_object.h"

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

/** \brief Indicates socket callback result */
typedef enum ebisu_sock_code_t {
    /** \brief Return this code when operation succeed. */
    EBISU_SOCK_OK,

    /** \brief Return this code when operation failed. */
    EBISU_SOCK_FAIL,

    /** \brief Return this code when operation is in progress.
     *
     * This code is used when the underlying socket is non-blocking mode, as
     * the mbedTLS and PolarSSL sockets can be over a transport that doesn't
     * block. The operation is called again with the same arguments until it
     * returns EBISU_SOCK_OK or EBISU_SOCK_FAIL. A caller that gives up
     * meanwhile calls close instead, whichever operation returned this,
     * connect included: as khc does for a request that timed out or was
     * cancelled.
     */
    EBISU_SOCK_AGAIN
} ebisu_sock_code_t;

/** \brief Why a socket operation failed, as the socket can tell. See
 * ebisu_socket_ops_t::last_error. */
typedef enum ebisu_sock_error_t {
    /** \brief Nothing failed, or the socket can't tell why. */
    EBISU_SOCK_ERROR_NONE,
    /** \brief The host name didn't resolve. The detail is the resolver's
     * error, such as getaddrinfo()'s. */
    EBISU_SOCK_ERROR_DNS,
    /** \brief None of the host's addresses took the connection. The detail
     * is the system's error, as errno has it. */
    EBISU_SOCK_ERROR_CONNECT,
    /** \brief TLS failed, in the handshake or after it, for another reason
     * than the server's certificate. The detail is the TLS library's error. */
    EBISU_SOCK_ERROR_TLS,
    /** \brief The server's certificate was refused. The detail is why, as
     * the TLS library says it, such as OpenSSL's X509_V_ERR_* codes. */
    EBISU_SOCK_ERROR_VERIFY,
    /** \brief A timeout ran out: looking the host up, connecting, sending or
     * receiving. */
    EBISU_SOCK_ERROR_TIMEOUT,
    /** \brief The peer closed or reset the connection. */
    EBISU_SOCK_ERROR_CLOSED,
    /** \brief Another failure. The detail is the system's error, if there is
     * one. */
    EBISU_SOCK_ERROR_OTHER,
    /** \brief The TLS handshake failed as the server and the socket have no
     * TLS version or cipher suite in common: the server refused the handshake
     * with an alert that says so, protocol_version, handshake_failure or
     * insufficient_security, or answered with a version older than the socket
     * takes. Most often a server that takes only TLS 1.0 or 1.1, or TLS 1.2
     * without the suites the socket offers. handshake_failure is also what
     * some servers answer for other reasons. The detail is the TLS library's
     * error, as for EBISU_SOCK_ERROR_TLS. Added after the others, so that they
     * keep their values. */
    EBISU_SOCK_ERROR_TLS_MISMATCH,
    /** \brief The application's setup refused the connection: the callback
     * of ebisu_socket_options_t returned false. The detail is 0. Added after
     * the others, so that they keep their values. */
    EBISU_SOCK_ERROR_SETUP
} ebisu_sock_error_t;

/** \brief How a TLS socket checks the server's certificate.
 *
 * Every mode encrypts the connection. Only EBISU_TLS_VERIFY_FULL, the
 * default, and EBISU_TLS_VERIFY_CHAIN tell the server from whoever else may
 * answer for its address, with a certificate a CA trusted issued; a pin, from
 * whoever lacks that certificate's key. The others are for servers whose
 * certificates no CA issued, such as devices on a local network that make
 * their own.
 *
 * The TLS ports take one with ebisu_openssl_tls_set_verify(),
 * ebisu_mbedtls_tls_set_verify() and ebisu_schannel_socket_set_verify().
 */
typedef enum ebisu_tls_verify_t {
    /** \brief The certificate chains to a CA certificate trusted, is in
     * date, and is issued for the host connected to: one of its DNS
     * subjectAltNames matches the host. One without any is matched by its
     * subject's commonName by OpenSSL before 4.1 and by mbedTLS, and not at
     * all by OpenSSL 4.1 and later, as RFC 9525 has it; Schannel checks it as
     * Windows does. The default. */
    EBISU_TLS_VERIFY_FULL,
    /** \brief As EBISU_TLS_VERIFY_FULL, but issued for any host: for a
     * private CA whose certificates don't name the address their servers are
     * reached at, such as an IP address on a local network. */
    EBISU_TLS_VERIFY_CHAIN,
    /** \brief The certificate, or its public key, has the SHA-256 given, its
     * pin: the server's own certificate, known beforehand. Nothing else of it
     * is checked, neither its chain, its dates nor its names. A pin of the
     * public key, its SubjectPublicKeyInfo in DER, stays the same across
     * certificates for the same key. */
    EBISU_TLS_VERIFY_PIN,
    /** \brief Any certificate. The connection is encrypted, but whoever
     * answers for the server's address is taken for it: for a network where
     * nobody else can, or for trying a server out. Each connection logs a
     * warning that the server wasn't verified. */
    EBISU_TLS_VERIFY_NONE
} ebisu_tls_verify_t;

/** \brief The size of a pin: a SHA-256, in bytes. See
 * ebisu_tls_verify_t#EBISU_TLS_VERIFY_PIN. */
#define EBISU_TLS_PIN_SIZE 32

/** \brief A socket. See struct ebisu_socket_t. */
typedef struct ebisu_socket_t ebisu_socket_t;

/** \brief What a socket does.
 *
 * The platform's ports implement these, and an application can for an
 * environment of its own, doing TLS inside them unless the connection is
 * insecure. khc and kmqtt call them, and so can an application, for a protocol
 * of its own. See ebisu_object.h for how self leads to the socket's state.
 */
typedef struct ebisu_socket_ops_t {
    /** \brief Connects to the server.
     *
     * \param [in] self The socket.
     * \param [in] host Host name.
     * \param [in] port TCP port number.
     */
    ebisu_sock_code_t (*connect)(ebisu_socket_t* self, const char* host, uint16_t port);

    /** \brief Sends data to the server.
     *
     * Called repeatedly until the whole request is sent: it may send fewer
     * bytes than asked.
     *
     * \param [in] self The socket.
     * \param [in] buffer Data to send.
     * \param [in] length Length of buffer.
     * \param [out] out_sent_length How many bytes were sent.
     */
    ebisu_sock_code_t (*send)(ebisu_socket_t* self, const char* buffer, size_t length,
            size_t* out_sent_length);

    /** \brief Receives data from the server.
     *
     * Called repeatedly until out_actual_length is set to 0, which, with
     * EBISU_SOCK_OK, means the server closed the connection.
     *
     * \param [in] self The socket.
     * \param [out] buffer Where data read from the socket must be written.
     * \param [in] length_to_read Maximum size requested to read.
     * \param [out] out_actual_length How many bytes were read.
     */
    ebisu_sock_code_t (*recv)(ebisu_socket_t* self, char* buffer, size_t length_to_read,
            size_t* out_actual_length);

    /** \brief Closes the socket.
     *
     * \param [in] self The socket.
     */
    ebisu_sock_code_t (*close)(ebisu_socket_t* self);

    /** \brief Whether the last receive failed because its timeout ran out.
     *
     * Optional. ebisu asks it only of an MQTT client's socket, such as kmqtt's,
     * and an application can of a socket of its own. Its recv
     * returns EBISU_SOCK_FAIL both when its receive timeout runs out with
     * nothing received, which is routine on an idle connection, and when the
     * connection is lost. This tells the two apart. It is called right after
     * such an EBISU_SOCK_FAIL, before any other operation on the socket. See
     * kmqtt_set_socket() for what kmqtt does with the answer, and without
     * one.
     *
     * \param [in] self The socket.
     * \return true if the receive failed because its timeout ran out, false if
     * it failed for any other reason.
     */
    bool (*recv_timed_out)(ebisu_socket_t* self);

    /** \brief Why the last operation that returned EBISU_SOCK_FAIL failed.
     *
     * Optional. Asked right after such a failure of connect, send or recv,
     * before closing the socket. khc asks it so, and khc_get_sock_error()
     * gives the answer. An application can ask its MQTT socket from the
     * callback set by kii_set_cb_mqtt_event(), and a socket of its own after a
     * failure of its own.
     *
     * \param [in] self The socket.
     * \param [out] out_detail More of it, as each ebisu_sock_error_t says, or 0.
     * \return Why, or EBISU_SOCK_ERROR_NONE if the socket can't tell.
     */
    ebisu_sock_error_t (*last_error)(ebisu_socket_t* self, long* out_detail);

    /** \brief Waits for recv to have something to return.
     *
     * Optional, and for any caller: of ebisu's, kmqtt waits with it for the next packet as long as its wait
     * is asked to, which kii's push task, when kii_mqtt_publish() may give it
     * a message to send, asks a little at a time, rather than in a recv that
     * can last the receive timeout, so that a message given meanwhile is sent
     * soon: without it, kmqtt waits in recv. khc
     * asks it, with a timeout of 0, before each part of a request it sends,
     * and after a send that failed, for a response the server sent before the
     * request ended, which it then reads, as RFC 9112, section 9.5, has a
     * client do: without it, khc reads once the request is sent. It is called
     * from the task that calls the other operations, never at the same time
     * as one.
     *
     * It returns once recv would return without waiting: with data, counting
     * what the socket has received and not yet returned, such as decrypted
     * TLS data, with the end of the stream, or with a failure. What carries no
     * data isn't any of these, such as a TLS record without any, a TLS 1.3
     * server's session tickets among them, or part of a record: the socket
     * reads it without waiting, and goes on waiting. Waiting must not change
     * what recv then returns, the end of the stream or a failure it came to
     * included.
     *
     * \param [in] self The socket.
     * \param [in] timeout_ms The longest to wait, in milliseconds.
     * \return true once recv would return without waiting, false if timeout_ms
     * ran out first.
     */
    bool (*recv_wait)(ebisu_socket_t* self, uint32_t timeout_ms);
} ebisu_socket_ops_t;

/** \brief A socket.
 *
 * Embed it in the struct holding the socket's state, as ebisu_object.h shows.
 */
struct ebisu_socket_t {
    const ebisu_socket_ops_t* ops; /**< \brief What the socket does. */
};

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC visibility pop
#endif

#ifdef __cplusplus
}
#endif

#endif /* EBISU_SOCKET_H */
/* vim:set ts=4 sts=4 sw=4 et fenc=UTF-8 ff=unix: */
