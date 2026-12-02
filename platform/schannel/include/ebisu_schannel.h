/**
 * @file ebisu_schannel.h
 * @brief A socket of Schannel over Winsock.
 */
#ifndef EBISU_SCHANNEL_H
#define EBISU_SCHANNEL_H

#include <winsock2.h>
#ifndef SECURITY_WIN32
#define SECURITY_WIN32
#endif
#include <security.h>

#include <ebisu_clock.h>
#include <ebisu_log.h>
#include <ebisu_socket.h>
#include <ebisu_socket_options.h>

/* The library is compiled with hidden visibility, so what this header declares
   is exactly what a shared object built with it exports. */
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC visibility push(default)
#endif

#ifdef __cplusplus
extern "C" {
#endif

/**
 * \brief A TLS connection over a Winsock socket, with Schannel through SSPI.
 *
 * Schannel negotiates TLS 1.2, and nothing older, whatever versions the
 * system enables, and the socket checks the server's certificate itself, with crypt32: a
 * chain to a root in the Windows root store, valid for server authentication,
 * issued for the host, and in date at the time of the clock set by
 * ebisu_schannel_socket_set_clock(), or the system's without one, unless
 * ebisu_schannel_socket_set_verify() says otherwise. Revocation
 * isn't checked. A host given as an IPv4 or IPv6 address, in any form
 * ebisu_dns_parse_address() takes, is checked against the addresses the
 * certificate is issued for, by the socket itself, and not against its names,
 * and the server is sent no server name then. A receive that times out is EBISU_SOCK_FAIL, which
 * recv_timed_out tells from a lost connection, and leaves the connection as it
 * was. One serves one connection at a time, and is used again for the next once
 * closed. Why an operation failed, its last_error says: a host that didn't
 * resolve, with GetAddrInfoExW()'s error, an address that refused, with the
 * Winsock error, a certificate refused, with the CERT_E_* or TRUST_E_* code, a
 * server with no TLS version or cipher suite in common with Windows,
 * EBISU_SOCK_ERROR_TLS_MISMATCH, with the SSPI status, another TLS failure,
 * with the SSPI status, a timeout, or a peer that closed or reset the
 * connection, with the Winsock error if there is one. It also goes to the
 * logger set by ebisu_schannel_socket_set_logger(), if any, with a line for
 * the mismatch that says so.
 * Winsock has to have been started, with WSAStartup(), before the first
 * connection. Needs Windows 8 or later, for a lookup that can be cancelled.
 */
typedef struct ebisu_schannel_socket_t {
    ebisu_socket_t base; /**< \brief What ebisu is given. */
    /* Receive and send timeouts in seconds; 0 waits for ever. */
    unsigned int to_recv; /**< \private */
    unsigned int to_send; /**< \private */
    /* Bounds looking up the host, each attempt to connect to an address, and
       the TLS handshake, in seconds; 0 waits for ever. */
    unsigned int to_connect; /**< \private */
    /* Whether a handshake is under way, with a time to take, and when it
       started, by GetTickCount64(). */
    int handshaking; /**< \private */
    unsigned long long handshake_start_ms; /**< \private */
    /* The time the server's certificate is checked at, or NULL for the
       system's. See ebisu_clock_t. */
    ebisu_clock_t* clock; /**< \private */
    /* How the server's certificate is checked, and the pin it has to have. */
    ebisu_tls_verify_t verify; /**< \private */
    unsigned char pin[EBISU_TLS_PIN_SIZE]; /**< \private */

    /* The server's name, which its certificate must be issued for. */
    char host[256]; /**< \private */
    SOCKET socket; /**< \private */
    /* A copy of the credentials every socket shares, while connected. */
    CredHandle cred; /**< \private */
    int has_cred; /**< \private */
    CtxtHandle ctxt; /**< \private */
    int has_ctxt; /**< \private */
    SecPkgContext_StreamSizes sizes; /**< \private */

    /* What has been received from the peer and not yet returned. recv_buf
       holds TLS records as they came off the socket, recv_len bytes of them.
       DecryptMessage() decrypts a record in place, so once one has been
       decrypted its plaintext, the plain_len bytes at plain, lies inside the
       first record_len bytes of recv_buf, and anything after those is the
       start of the next record. */
    char* recv_buf; /**< \private */
    size_t recv_len; /**< \private */
    size_t record_len; /**< \private */
    char* plain; /**< \private */
    size_t plain_len; /**< \private */
    /* The peer ended the stream: TLS close_notify, or the end of the TCP
       stream at a record boundary. */
    int peer_closed; /**< \private */
    /* A failure recv_wait came to before recv could, for recv to return,
       whose error is the socket's last. */
    int kept_failure; /**< \private */
    /* Whether the last receive failed because nothing arrived within
       to_recv, for recv_timed_out. */
    int recv_timed_out; /**< \private */
    /* Where diagnostics go, or NULL for nowhere. */
    ebisu_logger_t* logger; /**< \private */
    /* Why the last operation that returned EBISU_SOCK_FAIL failed, for
       last_error, and more of it. */
    ebisu_sock_error_t error; /**< \private */
    long error_detail; /**< \private */

    /* What ebisu_schannel_socket_set_keepalive() sets: the idle time, 0 for no
       keepalive, the interval and the count. */
    unsigned int keepalive_idle; /**< \private */
    unsigned int keepalive_interval; /**< \private */
    unsigned int keepalive_count; /**< \private */
    /* What ebisu_schannel_socket_set_nodelay() sets. */
    bool nodelay; /**< \private */

    /* The first bytes the server sent in the handshake, first_len of them:
       an alert's record whole, or a record's header and more. */
    unsigned char first_bytes[7]; /**< \private */
    size_t first_len; /**< \private */
    /* What the connection open negotiated, for
       ebisu_schannel_socket_get_protocol() and _get_cipher(): NULL and empty
       while there is none, or while Windows doesn't say. */
    const char* protocol; /**< \private */
    char cipher[64]; /**< \private */

    /* A record being encrypted: header, at most cbMaximumMessage bytes of
       data, and trailer. */
    char* send_buf; /**< \private */

    /* The address the last connection was made to, a struct sockaddr of at
       most 28 bytes, a struct sockaddr_in6's size, and its size, 0 for none.
       The next connection tries it first if the host still has it. */
    unsigned char last_address[28]; /**< \private */
    unsigned char last_address_size; /**< \private */

    /* Bounds the handshake, in seconds, or 0 for to_connect's. */
    unsigned int to_handshake; /**< \private */
    /* What ebisu_schannel_socket_set_setup() sets. */
    ebisu_socket_setup_t setup; /**< \private */
    void* setup_userdata; /**< \private */
} ebisu_schannel_socket_t;

/**
 * \brief The TLS settings sockets share: how they check the server's
 * certificate, their clock, and the handshake's time.
 *
 * Schannel's credentials, the CA certificates of the Windows root store and
 * its session cache are the system's, which every socket shares: this holds
 * what ebisu_schannel_socket_init_options() sets each socket up with, the
 * same as a TLS configuration of another port's. Set it up with
 * ebisu_schannel_tls_init_options(). It holds nothing to free.
 */
typedef struct ebisu_schannel_tls_t {
    ebisu_tls_verify_t verify; /**< \private */
    unsigned char pin[EBISU_TLS_PIN_SIZE]; /**< \private */
    ebisu_clock_t* clock; /**< \private */
    unsigned int to_handshake; /**< \private */
} ebisu_schannel_tls_t;

/**
 * \brief Sets up the TLS settings from options.
 *
 * It keeps verify and pin, the clock and to_handshake, for the sockets
 * ebisu_schannel_socket_init_options() sets up with them. Refused: ca and
 * ca_file, as the socket checks certificates against the Windows root store;
 * resumption other than EBISU_TLS_RESUMPTION_DEFAULT, as Schannel's session
 * cache is the system's; EBISU_TLS_VERIFY_PIN without a pin, and a verify that
 * isn't one. system isn't needed.
 *
 * \param [out] tls The settings.
 * \param [in] options The options, which aren't kept.
 * \return Whether it took them all: if not, the options' logger says which it
 * refused.
 */
bool ebisu_schannel_tls_init_options(ebisu_schannel_tls_t* tls,
        const ebisu_tls_options_t* options);

/**
 * \brief Clears the socket, with its timeouts, and makes base a socket of it.
 *
 * \param [out] sock The socket.
 * \param [in] to_recv Receive timeout in seconds, 0 for none. For MQTT, the
 * one given to kmqtt_set_socket() with it.
 * \param [in] to_send Send timeout in seconds, 0 for none. It bounds looking
 * up the host and each attempt to connect too, unless
 * ebisu_schannel_socket_set_connect_timeout() sets another.
 */
void ebisu_schannel_socket_init(
        ebisu_schannel_socket_t* sock,
        unsigned int to_recv,
        unsigned int to_send);

/**
 * \brief Sets how long connecting may take.
 *
 * The host is looked up with GetAddrInfoExW(), and its addresses tried in the
 * order it gives them, IPv6 and IPv4, until one connects. The timeout bounds
 * the lookup, each attempt to connect to an address, and then the TLS
 * handshake, each for as long, unless
 * ebisu_schannel_socket_set_handshake_timeout() sets the handshake's. The
 * receive timeout bounds each wait for the
 * server within the handshake too, and not how many there are: by it alone,
 * a server that says nothing to a socket with no receive timeout, or a
 * little at a time, would keep connect from returning. A lookup the timeout
 * cuts short is cancelled, with GetAddrInfoExCancel(), and the connect fails
 * with EBISU_SOCK_ERROR_TIMEOUT.
 *
 * \param [out] sock The socket.
 * \param [in] seconds 0 for no bound: the lookup takes as long as the system's
 * resolver does, an attempt as long as the system's TCP does, and the
 * handshake as long as the server does within the receive timeout.
 */
void ebisu_schannel_socket_set_connect_timeout(ebisu_schannel_socket_t* sock,
        unsigned int seconds);

/**
 * \brief Sets how long the TLS handshake may take, once the TCP connection is
 * made.
 *
 * In place of the connect timeout, which bounds it unless this is set. The
 * receive timeout bounds each wait within it too.
 *
 * \param [out] sock The socket.
 * \param [in] seconds 0, as the socket starts, for the connect timeout's.
 */
void ebisu_schannel_socket_set_handshake_timeout(ebisu_schannel_socket_t* sock,
        unsigned int seconds);

/**
 * \brief Sets what sets each connection up with what the setters don't have.
 *
 * It is called at EBISU_SOCKET_STAGE_TCP, with the socket's SOCKET, for each
 * address connected to, and at EBISU_SOCKET_STAGE_TLS, before the handshake,
 * with the CredHandle* it is made with, which the callback may point at
 * credentials of its own, such as with SCH_CREDENTIALS's protocol versions or
 * cipher suites, for that connection: they have to outlive it, and the socket
 * doesn't free them. See ebisu_socket_setup_t.
 *
 * \param [out] sock The socket.
 * \param [in] setup The callback, or NULL, as the socket starts, for none.
 * \param [in] userdata What setup is given.
 */
void ebisu_schannel_socket_set_setup(ebisu_schannel_socket_t* sock,
        ebisu_socket_setup_t setup, void* userdata);

/**
 * \brief Clears the socket, sets it up with the options and the TLS settings,
 * and makes base a socket of it.
 *
 * As ebisu_schannel_socket_init(), each setter with its option, and the
 * verification, clock and handshake's bound tls was set up with by
 * ebisu_schannel_tls_init_options(). Refused, as by
 * ebisu_win32_tcp_socket_init_options(), where the headers have no way to set
 * them: keepalive's times.
 *
 * \param [out] sock The socket.
 * \param [in] tls The TLS settings, which are copied.
 * \param [in] options The options, which are copied.
 * \return Whether it took them all: if not, the socket isn't to be used, and
 * the logger says which it refused.
 */
bool ebisu_schannel_socket_init_options(ebisu_schannel_socket_t* sock,
        const ebisu_schannel_tls_t* tls, const ebisu_socket_options_t* options);

/**
 * \brief Sets how the socket's connections check the server's certificate.
 *
 * Every connection is checked in full unless this says otherwise: see
 * ebisu_tls_verify_t for what each mode checks, and what it doesn't. With
 * EBISU_TLS_VERIFY_CHAIN, the chain and the dates are checked as in full, at
 * the clock's time, the name ignored as SECURITY_FLAG_IGNORE_CERT_CN_INVALID
 * has it; with EBISU_TLS_VERIFY_PIN or EBISU_TLS_VERIFY_NONE, they aren't,
 * and the Windows root store isn't used. A pin is the SHA-256 of the server's
 * certificate in DER, or of its public key's SubjectPublicKeyInfo in DER. A
 * certificate without the pin is refused with TRUST_E_EXPLICIT_DISTRUST.
 *
 * \param [out] sock The socket.
 * \param [in] verify How the server's certificate is checked.
 * \param [in] pin With EBISU_TLS_VERIFY_PIN, the EBISU_TLS_PIN_SIZE bytes of
 * the pin; otherwise ignored, and may be NULL.
 * \return true, or false, leaving the socket as it was, for
 * EBISU_TLS_VERIFY_PIN without a pin, or a mode that isn't one.
 */
bool ebisu_schannel_socket_set_verify(ebisu_schannel_socket_t* sock,
        ebisu_tls_verify_t verify, const unsigned char* pin);

/**
 * \brief Sets the clock the server's certificate is checked at the time of.
 *
 * See ebisu_clock_t for how a certificate is checked while the clock has only
 * a lower bound of the time.
 *
 * \param [out] sock The socket.
 * \param [in] clock The clock, or NULL for the system's time.
 */
void ebisu_schannel_socket_set_clock(ebisu_schannel_socket_t* sock, ebisu_clock_t* clock);

/**
 * \brief Sets where the socket's diagnostics go.
 *
 * Why an operation failed, at EBISU_LOG_ERROR: a host that didn't resolve or
 * connect, a certificate refused and why, Schannel's or Winsock's error, with
 * the system's text for it. A receive that times out isn't one.
 *
 * Built with EBISU_NO_LOG, as -DEBISU_LOG=OFF builds it, the socket logs
 * nothing.
 *
 * \param [out] sock The socket.
 * \param [in] logger The logger, which has to outlive the socket, or NULL, as
 * the socket starts, for the diagnostics to go nowhere.
 */
void ebisu_schannel_socket_set_logger(ebisu_schannel_socket_t* sock, ebisu_logger_t* logger);

/**
 * \brief Sets whether TCP checks an idle connection is still there.
 *
 * As ebisu_win32_tcp_socket_set_keepalive() does, for the TCP connection the
 * TLS goes over: from the next connect, SO_KEEPALIVE, with TCP_KEEPIDLE,
 * TCP_KEEPINTVL and TCP_KEEPCNT from Windows 10, version 1709, and what
 * Windows refuses said at EBISU_LOG_WARNING. A peer that has gone is noticed
 * within about idle_s + interval_s * count seconds of the connection going
 * idle.
 *
 * \param [out] sock The socket.
 * \param [in] idle_s Seconds idle before the first probe, or 0 for no
 * keepalive, as the socket starts.
 * \param [in] interval_s Seconds between probes, or 0 for the system's.
 * \param [in] count Probes unanswered before the connection is given up, or
 * 0 for the system's.
 */
void ebisu_schannel_socket_set_keepalive(ebisu_schannel_socket_t* sock,
        unsigned int idle_s, unsigned int interval_s, unsigned int count);

/**
 * \brief Sets whether what is sent goes at once, with TCP_NODELAY.
 *
 * As ebisu_win32_tcp_socket_set_nodelay() does, for the TCP connection the TLS
 * goes over, from the next connect: the handshake's messages too.
 *
 * \param [out] sock The socket.
 * \param [in] nodelay true to send at once.
 */
void ebisu_schannel_socket_set_nodelay(ebisu_schannel_socket_t* sock, bool nodelay);

/**
 * \brief The TLS version the connection open negotiated.
 *
 * As SECPKG_ATTR_CONNECTION_INFO has it, named as the other ports name it:
 * "TLSv1.2" or "TLSv1.3", or "TLSv1" and "TLSv1.1" where Windows enables
 * them.
 *
 * \param [in] sock The socket.
 * \return The version, or NULL while there is no connection: before a
 * connect, after one that failed, and once closed.
 */
const char* ebisu_schannel_socket_get_protocol(const ebisu_schannel_socket_t* sock);

/**
 * \brief The cipher suite the connection open negotiated.
 *
 * Its standard name, as SECPKG_ATTR_CIPHER_INFO gives it from Windows 10 on,
 * such as "TLS_ECDHE_RSA_WITH_AES_256_GCM_SHA384" or
 * "TLS_AES_256_GCM_SHA384".
 *
 * \param [in] sock The socket.
 * \return The suite, or NULL while there is no connection, or where Windows
 * doesn't say.
 */
const char* ebisu_schannel_socket_get_cipher(const ebisu_schannel_socket_t* sock);

#ifdef __cplusplus
}
#endif

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC visibility pop
#endif

#endif /* EBISU_SCHANNEL_H */
/* vim:set ts=4 sts=4 sw=4 et fenc=UTF-8 ff=unix: */
