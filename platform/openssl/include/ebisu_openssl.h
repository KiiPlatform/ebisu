/**
 * @file ebisu_openssl.h
 * @brief A socket of OpenSSL over BSD sockets.
 */
#ifndef EBISU_OPENSSL_H
#define EBISU_OPENSSL_H

#include <ebisu_clock.h>
#include <ebisu_log.h>
#include <ebisu_socket.h>
#include <ebisu_socket_options.h>
#include <openssl/ssl.h>
#include <stdbool.h>

/* The library is compiled with hidden visibility, so what this header declares
   is exactly what a shared object built with it exports. */
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC visibility push(default)
#endif

#ifdef __cplusplus
extern "C" {
#endif

/**
 * \brief A TLS connection over a blocking BSD socket, with OpenSSL.
 *
 * It verifies the server's certificate chain against the system's CA
 * certificates, and the host name, at the time of the clock set by
 * ebisu_openssl_socket_set_clock(), or the system's without one, against the
 * CA certificates of the configuration set by ebisu_openssl_socket_set_tls(),
 * or the system's without one. A host given as an IPv4 or IPv6 address, in
 * any form getaddrinfo() takes, is checked against the addresses the
 * certificate is issued for, not its names, and the server is sent no server
 * name. A receive that times out is EBISU_SOCK_FAIL,
 * which recv_timed_out tells from a lost connection. A send to a peer that
 * has gone fails, and never raises SIGPIPE. One serves one connection
 * at a time, and is used again for the next once closed. A connection offers
 * the server the session of the last one to the same host and port to resume,
 * from those its configuration keeps, which saves most of the handshake if the
 * server takes it. Why an operation failed, its last_error says: a host that
 * didn't resolve, with getaddrinfo()'s error, an address that refused, with
 * errno, a certificate rejected, with X509_V_ERR_*, a server with no TLS
 * version or cipher suite in common with the port, EBISU_SOCK_ERROR_TLS_MISMATCH,
 * another TLS failure, with OpenSSL's error code, a timeout, or a peer that
 * closed. It also goes to the logger set by ebisu_openssl_socket_set_logger(),
 * if any, with a line for the mismatch that says what the port needs: TLS 1.2
 * or later, and in TLS 1.2 ECDHE or DHE with AES-GCM or ChaCha20-Poly1305. OpenSSL 1.0.2 and
 * later, initialized and made thread-safe on first use.
 */
typedef struct ebisu_openssl_socket_t {
    ebisu_socket_t base; /**< \brief What ebisu is given. */
    SSL *ssl; /**< \private */
    /** \private The configuration connections are made with, or NULL for the
     * one with the system's CA certificates. */
    struct ebisu_openssl_tls_t* tls;
    int socket; /**< \private */
    unsigned int to_recv; /**< \private */
    unsigned int to_send; /**< \private */
    /** \private Bounds looking up the host, and each attempt to connect to
     * one of its addresses, in seconds, 0 for none. */
    unsigned int to_connect;
    /** \private SSL_get_error() and errno after the last SSL_read() that read
     * nothing, for recv_timed_out. */
    int recv_ssl_error;
    int recv_errno; /**< \private */
    /** \private Whether SSL_read() or SSL_write() ended the connection with an
     * error, after which SSL_shutdown() must not be called. */
    bool ssl_failed;
    /** \private The time the server's certificate is checked at, or NULL for
     * the system's. */
    ebisu_clock_t* clock;
    /** \private Whether the clock had the time, rather than a lower bound
     * only, when the connection was made. */
    bool time_exact;
    /** \private Where diagnostics go, or NULL for nowhere. */
    ebisu_logger_t* logger;
    /** \private The port of the connection open, which the sessions the
     * server gives are kept under, with its host. */
    uint16_t port;
    /** \private Why the last operation that returned EBISU_SOCK_FAIL failed,
     * for last_error, and more of it. */
    ebisu_sock_error_t error;
    long error_detail; /**< \private */
    /** \private What ebisu_openssl_socket_set_keepalive() sets: the idle
     * time, 0 for no keepalive, the interval and the count. */
    unsigned int keepalive_idle;
    unsigned int keepalive_interval; /**< \private */
    unsigned int keepalive_count; /**< \private */
    /** \private What ebisu_openssl_socket_set_nodelay() sets. */
    bool nodelay;
    /** \private The address the last connection was made to, a struct
     * sockaddr of at most 28 bytes, a struct sockaddr_in6's size, and its
     * size, 0 for none. The next connection tries it first if the host still
     * has it. */
    unsigned char last_address[28];
    unsigned char last_address_size; /**< \private */
    /** \private What recv_wait came to before recv could, for recv to return:
     * 0 for nothing, 1 for the end of the stream, 2 for a failure, which
     * kept_error and kept_detail are. */
    unsigned char kept;
    ebisu_sock_error_t kept_error; /**< \private */
    long kept_detail; /**< \private */
    /** \private Bounds the handshake, in seconds, or 0 for to_connect's. */
    unsigned int to_handshake;
    /** \private What ebisu_openssl_socket_set_setup() sets. */
    ebisu_socket_setup_t setup;
    void* setup_userdata; /**< \private */
} ebisu_openssl_socket_t;

/**
 * \brief The TLS configuration connections share.
 *
 * One SSL_CTX, with the CA certificates servers' certificates have to chain
 * to, set up once rather than for each connection. Sockets of any number of
 * tasks may share one. It keeps the TLS sessions of the last connections to a
 * few hosts, for the next connection to each to resume, until it is freed.
 * Sockets without a configuration share the one with the system's CA
 * certificates, which is never freed.
 */
typedef struct ebisu_openssl_tls_t {
    SSL_CTX* ssl_ctx; /**< \private */
    /** \private The clock and the handshake's bound
     * ebisu_openssl_tls_init_options() was given, for
     * ebisu_openssl_socket_init_options() to set its sockets. */
    ebisu_clock_t* clock;
    unsigned int to_handshake; /**< \private */
} ebisu_openssl_tls_t;

/**
 * \brief Sets up a TLS configuration.
 *
 * Its connections are TLS 1.2 or later, and in TLS 1.2 take only suites with
 * forward secrecy and authenticated encryption: ECDHE or DHE, with AES-GCM or
 * ChaCha20-Poly1305. So are those of the configuration sockets without one
 * share.
 *
 * For a device without the system's CA certificates, or with them where
 * OpenSSL doesn't look, give the CA certificates the servers' chain to.
 * Without either, the system's are used, from where OpenSSL was built to find
 * them, as when no configuration is set.
 *
 * \param [out] tls The configuration.
 * \param [in] ca_file File of PEM CA certificates, or NULL.
 * \param [in] ca_path Directory of CA certificates named by their hash, as
 * openssl rehash or c_rehash names them, or NULL.
 * \param [out] out_error OpenSSL's error when it fails, and 0 when it doesn't:
 * the first of this call's in OpenSSL's error queue on the calling thread,
 * which ERR_error_string_n() gives the text of, for a log. The queue is left
 * with the rest, for ERR_get_error(). NULL for none.
 * \return Whether it did: false if the certificates couldn't be loaded or
 * OpenSSL failed.
 */
bool ebisu_openssl_tls_init(ebisu_openssl_tls_t* tls, const char* ca_file, const char* ca_path,
        unsigned long* out_error);

/**
 * \brief Sets up a TLS configuration from options.
 *
 * As ebisu_openssl_tls_init(), with the CA certificates of ca, which it reads
 * as OpenSSL 1.0.2 and later read PEM and DER, or of ca_file, or the system's
 * without either; then ebisu_openssl_tls_set_verify() with verify and pin, and
 * ebisu_openssl_tls_set_session_lifetime() with what resumption asks, 0 for
 * EBISU_TLS_RESUMPTION_OFF. It keeps clock and to_handshake for the sockets
 * ebisu_openssl_socket_init_options() sets up with it. system isn't needed:
 * OpenSSL times its sessions, and the socket its handshake. Refused: ca with
 * ca_file, EBISU_TLS_VERIFY_PIN without a pin, and a verify or resumption that
 * isn't one.
 *
 * \param [out] tls The configuration.
 * \param [in] options The options, which aren't kept.
 * \param [out] out_error OpenSSL's error when it fails for OpenSSL, as for
 * ebisu_openssl_tls_init(), and 0 when it doesn't, or refused an option. NULL
 * for none.
 * \return Whether it did: if not, the configuration holds nothing to free, and
 * a refused option is said to the options' logger.
 */
bool ebisu_openssl_tls_init_options(ebisu_openssl_tls_t* tls, const ebisu_tls_options_t* options,
        unsigned long* out_error);

/**
 * \brief OpenSSL's configuration, for settings of the application's.
 *
 * Such as the cipher suites, SSL_CTX_set_cipher_list() and
 * SSL_CTX_set_ciphersuites(), or the lowest version,
 * SSL_CTX_set_min_proto_version(), changed after the configuration is set up
 * and before the first connection. Its certificate store, verification,
 * session cache and the callbacks the port set are the port's to keep. A
 * setting for each connection is the socket's setup's, at
 * EBISU_SOCKET_STAGE_TLS: see ebisu_openssl_socket_set_setup().
 *
 * \param [in] tls The configuration, set up.
 * \return Its SSL_CTX.
 */
SSL_CTX* ebisu_openssl_tls_ssl_ctx(ebisu_openssl_tls_t* tls);

/**
 * \brief Frees a TLS configuration.
 *
 * Connections still open keep what they need of it, but no socket may connect
 * with it any more.
 *
 * \param [in,out] tls The configuration.
 */
void ebisu_openssl_tls_free(ebisu_openssl_tls_t* tls);

/**
 * \brief Sets how the configuration's connections check the server's
 * certificate.
 *
 * Every connection is checked in full unless this says otherwise: see
 * ebisu_tls_verify_t for what each mode checks, and what it doesn't. With
 * EBISU_TLS_VERIFY_CHAIN, the chain and the dates are checked as in full, at
 * the clock's time; with EBISU_TLS_VERIFY_PIN or EBISU_TLS_VERIFY_NONE, they
 * aren't, and the configuration's CA certificates aren't used. A pin is the
 * SHA-256 of the server's certificate in DER,
 * `openssl x509 -in cert.pem -outform der | openssl dgst -sha256`, or of its
 * public key's SubjectPublicKeyInfo in DER,
 * `openssl x509 -in cert.pem -pubkey -noout | openssl pkey -pubin -outform der | openssl dgst -sha256`.
 *
 * Set it before any socket connects with the configuration. The TLS sessions
 * it keeps, which connections resume without a certificate, are dropped. The
 * configuration sockets without one share is always checked in full.
 *
 * \param [in,out] tls The configuration.
 * \param [in] verify How servers' certificates are checked.
 * \param [in] pin With EBISU_TLS_VERIFY_PIN, the EBISU_TLS_PIN_SIZE bytes of
 * the pin; otherwise ignored, and may be NULL.
 * \return true, or false, leaving the configuration as it was, for
 * EBISU_TLS_VERIFY_PIN without a pin, a mode that isn't one, a configuration
 * that wasn't set up, or memory that ran out.
 */
bool ebisu_openssl_tls_set_verify(ebisu_openssl_tls_t* tls, ebisu_tls_verify_t verify,
        const unsigned char* pin);

/**
 * \brief Sets for how long the configuration's connections resume a session.
 *
 * A connection offers the server the session of the last one to the same host
 * and port, which the server may resume, sending neither its certificate nor
 * a key exchange. Then no certificate is checked: the server's was checked
 * when the session was made. A session is offered for this long after that,
 * however often it is resumed meanwhile, and the next connection makes a full
 * handshake, which checks the certificate again. An hour unless set, as for
 * the configuration sockets without one share; 0 resumes none.
 * \param [in,out] tls The configuration.
 * \param [in] seconds How long a session is offered after its certificate was
 * checked.
 * \return true, or false, changing nothing, for a configuration that wasn't
 * set up, or that has no room for sessions, as when memory ran out.
 */
bool ebisu_openssl_tls_set_session_lifetime(ebisu_openssl_tls_t* tls, unsigned int seconds);

/**
 * \brief Clears the socket, with its timeouts, and makes base a socket of it.
 *
 * \param [out] sock The socket.
 * \param [in] to_recv Receive timeout in seconds, 0 for none. For MQTT, the
 * one given to kmqtt_set_socket() with it.
 * \param [in] to_send Send timeout in seconds, 0 for none. It bounds looking
 * up the host and each attempt to connect too, unless
 * ebisu_openssl_socket_set_connect_timeout() sets another.
 */
void ebisu_openssl_socket_init(
        ebisu_openssl_socket_t* sock,
        unsigned int to_recv,
        unsigned int to_send);

/**
 * \brief Sets how long connecting may take.
 *
 * The host is looked up with getaddrinfo(), and its addresses tried in the
 * order it gives them, IPv6 and IPv4, until one connects. The timeout bounds
 * the lookup, each attempt to connect to an address, and then the TLS
 * handshake, each for as long, unless
 * ebisu_openssl_socket_set_handshake_timeout() sets the handshake's. The
 * receive and send timeouts bound each wait
 * for the server within the handshake too, and not how many there are: by
 * them alone, a server that says nothing to a socket with no receive
 * timeout, or a little at a time, would keep connect from returning.
 *
 * getaddrinfo() can't be given a timeout: a lookup the timeout cuts short goes
 * on, on a thread of its own, for as long as the system's resolver takes. A
 * connect to the same host and port meanwhile, of any socket, waits for that
 * lookup, within its own timeout, rather than start another: lookups that
 * don't end leave a thread for each host and port, however often connects
 * time out on them.
 *
 * \param [out] sock The socket.
 * \param [in] seconds 0 for no bound: the lookup takes as long as the system's
 * resolver does, an attempt as long as the system's TCP does, and the
 * handshake as long as the server does within the receive and send timeouts.
 */
void ebisu_openssl_socket_set_connect_timeout(ebisu_openssl_socket_t* sock, unsigned int seconds);

/**
 * \brief Sets how long the TLS handshake may take, once the TCP connection is
 * made.
 *
 * In place of the connect timeout, which bounds it unless this is set. The
 * receive and send timeouts bound each wait within it too.
 *
 * \param [out] sock The socket.
 * \param [in] seconds 0, as the socket starts, for the connect timeout's.
 */
void ebisu_openssl_socket_set_handshake_timeout(ebisu_openssl_socket_t* sock,
        unsigned int seconds);

/**
 * \brief Sets what sets each connection up with what the setters don't have.
 *
 * It is called at EBISU_SOCKET_STAGE_TCP, with the socket's file descriptor,
 * an int, for each address connected to, and at EBISU_SOCKET_STAGE_TLS, with
 * the connection's SSL*, before the handshake. See ebisu_socket_setup_t.
 *
 * \param [out] sock The socket.
 * \param [in] setup The callback, or NULL, as the socket starts, for none.
 * \param [in] userdata What setup is given.
 */
void ebisu_openssl_socket_set_setup(ebisu_openssl_socket_t* sock, ebisu_socket_setup_t setup,
        void* userdata);

/**
 * \brief Clears the socket, sets it up with the options and the configuration,
 * and makes base a socket of it.
 *
 * As ebisu_openssl_socket_init(), each setter with its option,
 * ebisu_openssl_socket_set_tls() with tls, and the clock and the handshake's
 * bound tls was set up with by ebisu_openssl_tls_init_options(). Refused, as
 * by ebisu_posix_tcp_socket_init_options(), where the system has no way to set
 * them: keepalive's times.
 *
 * \param [out] sock The socket.
 * \param [in] tls The configuration, which has to outlive the socket's
 * connections.
 * \param [in] options The options, which are copied.
 * \return Whether it took them all: if not, the socket isn't to be used, and
 * the logger says which it refused.
 */
bool ebisu_openssl_socket_init_options(ebisu_openssl_socket_t* sock, ebisu_openssl_tls_t* tls,
        const ebisu_socket_options_t* options);

/**
 * \brief Sets the TLS configuration the socket connects with.
 *
 * \param [out] sock The socket.
 * \param [in] tls The configuration, which has to outlive the socket's
 * connections, or NULL for one with the system's CA certificates, which every
 * socket without one of its own shares.
 */
void ebisu_openssl_socket_set_tls(ebisu_openssl_socket_t* sock, ebisu_openssl_tls_t* tls);

/**
 * \brief Sets the clock the server's certificate is checked at the time of.
 *
 * See ebisu_clock_t for how a certificate is checked while the clock has only
 * a lower bound of the time.
 *
 * \param [out] sock The socket.
 * \param [in] clock The clock, or NULL for the system's time.
 */
void ebisu_openssl_socket_set_clock(ebisu_openssl_socket_t* sock, ebisu_clock_t* clock);

/**
 * \brief Sets where the socket's diagnostics go.
 *
 * Why an operation failed, at EBISU_LOG_ERROR: a host that didn't resolve or
 * connect, a certificate rejected and why, OpenSSL's error. A receive that
 * times out isn't one. And at EBISU_LOG_DEBUG, a connection that resumed a
 * session.
 *
 * Built with EBISU_NO_LOG, as -DEBISU_LOG=OFF builds it, the socket logs
 * nothing.
 *
 * \param [out] sock The socket.
 * \param [in] logger The logger, which has to outlive the socket, or NULL, as
 * the socket starts, for the diagnostics to go nowhere.
 */
void ebisu_openssl_socket_set_logger(ebisu_openssl_socket_t* sock, ebisu_logger_t* logger);

/**
 * \brief Sets whether TCP checks an idle connection is still there.
 *
 * As ebisu_posix_tcp_socket_set_keepalive() does, for the TCP connection the
 * TLS goes over: from the next connect, SO_KEEPALIVE, with TCP_KEEPIDLE
 * (TCP_KEEPALIVE on macOS), TCP_KEEPINTVL and TCP_KEEPCNT where the system
 * has them, and what it can't set or refuses said at EBISU_LOG_WARNING. A peer
 * that has gone is noticed within about idle_s + interval_s * count seconds of
 * the connection going idle.
 *
 * \param [out] sock The socket.
 * \param [in] idle_s Seconds idle before the first probe, or 0 for no
 * keepalive, as the socket starts.
 * \param [in] interval_s Seconds between probes, or 0 for the system's.
 * \param [in] count Probes unanswered before the connection is given up, or
 * 0 for the system's.
 */
void ebisu_openssl_socket_set_keepalive(ebisu_openssl_socket_t* sock,
        unsigned int idle_s, unsigned int interval_s, unsigned int count);

/**
 * \brief Sets whether what is sent goes at once, with TCP_NODELAY.
 *
 * As ebisu_posix_tcp_socket_set_nodelay() does, for the TCP connection the TLS
 * goes over, from the next connect: the handshake's messages too.
 *
 * \param [out] sock The socket.
 * \param [in] nodelay true to send at once.
 */
void ebisu_openssl_socket_set_nodelay(ebisu_openssl_socket_t* sock, bool nodelay);

/**
 * \brief The TLS version the connection open negotiated.
 *
 * As OpenSSL names it, with SSL_get_version(): "TLSv1.2" or "TLSv1.3".
 *
 * \param [in] sock The socket.
 * \return The version, which lasts as long as the connection does, or NULL
 * while there is none: before a connect, after one that failed, and once
 * closed.
 */
const char* ebisu_openssl_socket_get_protocol(const ebisu_openssl_socket_t* sock);

/**
 * \brief The cipher suite the connection open negotiated.
 *
 * As OpenSSL names it, with SSL_get_cipher_name(): in TLS 1.2 OpenSSL's own
 * names, such as "ECDHE-RSA-AES128-GCM-SHA256", and in TLS 1.3 the standard
 * ones, such as "TLS_AES_256_GCM_SHA384".
 *
 * \param [in] sock The socket.
 * \return The suite, which lasts as long as the connection does, or NULL
 * while there is none.
 */
const char* ebisu_openssl_socket_get_cipher(const ebisu_openssl_socket_t* sock);

#ifdef __cplusplus
}
#endif

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC visibility pop
#endif

#endif /* EBISU_OPENSSL_H */
/* vim:set ts=4 sts=4 sw=4 et fenc=UTF-8 ff=unix: */
