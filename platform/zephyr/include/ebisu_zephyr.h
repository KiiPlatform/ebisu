/**
 * @file ebisu_zephyr.h
 * @brief The system, a lock, a logger, sockets of plain TCP and of TLS, and
 * the name servers on Zephyr.
 *
 * Over Zephyr's kernel, its logging and its BSD sockets, as ebisu's Zephyr
 * module builds them: see zephyr/Kconfig. Zephyr's HTTP client and MQTT
 * library are ebisu_zephyr_http.h's and ebisu_zephyr_mqtt.h's. Needs Zephyr
 * 3.7 or later.
 */
#ifndef EBISU_ZEPHYR_H
#define EBISU_ZEPHYR_H

#include <ebisu_dns.h>
#include <ebisu_log.h>
#include <ebisu_socket.h>
#include <ebisu_socket_options.h>
#include <ebisu_system.h>

#include <zephyr/kernel.h>
#include <zephyr/net/socket.h>
#include <zephyr/net/tls_credentials.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * \brief The system on Zephyr.
 *
 * Each task is a thread of its own, of the stack size and priority the system
 * is initialized with, made with k_thread_create(), on a stack from
 * k_thread_stack_alloc(), and the thread itself from the kernel's heap,
 * k_malloc(): it needs CONFIG_DYNAMIC_THREAD, a heap,
 * CONFIG_HEAP_MEM_POOL_SIZE, and CONFIG_DYNAMIC_THREAD_ALLOC, or a pool of
 * CONFIG_DYNAMIC_THREAD_POOL_SIZE stacks, of
 * CONFIG_DYNAMIC_THREAD_STACK_SIZE at least the size it is initialized with.
 * Without CONFIG_DYNAMIC_THREAD, the system makes no tasks. A thread that ends
 * can't free its own stack: the system frees it as it makes the next task,
 * once the thread is gone, so a task that ends and starts again, as the MQTT
 * task does when kii_start_push_task() is called again, takes no more than
 * one more stack.
 *
 * A delay is k_msleep(), for at least the time asked for, as Zephyr rounds a
 * timeout up to the next tick, resumed if k_wakeup() ends it early, and none,
 * for a delay of 0, a yield, k_yield().
 *
 * The monotonic clock is k_uptime_get(), the kernel's uptime in milliseconds,
 * of 64 bits: it doesn't wrap. It counts while the device sleeps as far as
 * the system timer does: with power management, through the states the timer
 * runs in, which on most SoCs are those Zephyr idles in, but not through a
 * state that stops it, such as suspend to RAM on some.
 *
 * Its locks, from ebisu_system_lock_create(), are ebisu_zephyr_lock_t's from
 * the kernel's heap, k_malloc(): with CONFIG_HEAP_MEM_POOL_SIZE.
 *
 * The system's clock, ebisu_system_clock()'s, is the one the application
 * keeps and sets with ebisu_zephyr_system_set_clock(), and none until then:
 * a board has no time of day of its own, unless an RTC or SNTP sets one.
 *
 * Initialize with ebisu_zephyr_system_init().
 */
typedef struct ebisu_zephyr_system_t {
    ebisu_system_t base; /**< \brief What ebisu is given. */
    size_t _stack_size; /**< \private */
    int _priority; /**< \private */
    ebisu_clock_t* _clock; /**< \private */
    /** \private The tasks that ended, whose stacks are to be freed. */
    sys_slist_t _ended;
    struct k_spinlock _ended_lock; /**< \private */
} ebisu_zephyr_system_t;

/**
 * \brief Initializes the system, and makes base a system of it.
 *
 * \param [out] system The system.
 * \param [in] stack_size The stack size of each task it makes, in bytes. A
 * task that makes TLS connections needs the most, for the handshake, unless
 * the TLS is offloaded: the Zephyr sample's tasks have 8 KB, with Zephyr's
 * TLS sockets.
 * \param [in] priority The priority of each task it makes, as
 * k_thread_create() takes it: a preemptible one, 0 or more, lower than the
 * network stack's threads, which its sockets wait for, and which are
 * cooperative unless CONFIG_NET_TC_THREAD_PREEMPTIVE.
 */
void ebisu_zephyr_system_init(ebisu_zephyr_system_t* system, size_t stack_size, int priority);

/**
 * \brief Set the clock the system gives, as ebisu_system_clock().
 *
 * Zephyr keeps no time of day of its own, so the system gives the one the
 * application keeps, as the FreeRTOS system does: see
 * ebisu_freertos_system_set_clock() for what that is. ebisu uses the
 * system's clock for nothing: set the clock on the TLS configuration, and a
 * clock that takes the time servers state on each kii_t, too. Set it before
 * tasks other than the caller's may ask for it: the system doesn't guard it.
 *
 * \param [out] system The system.
 * \param [in] clock The clock, which has to outlive the system's use of it; or
 * NULL for none, as the system has until this sets one.
 */
void ebisu_zephyr_system_set_clock(ebisu_zephyr_system_t* system, ebisu_clock_t* clock);

/**
 * \brief A lock that is a Zephyr mutex, a k_mutex.
 *
 * With priority inheritance, as Zephyr's mutexes have it. From threads, not
 * interrupts.
 *
 * Initialize with ebisu_zephyr_lock_init().
 */
typedef struct ebisu_zephyr_lock_t {
    ebisu_lock_t base; /**< \brief What ebisu is given. */
    struct k_mutex _mutex; /**< \private */
} ebisu_zephyr_lock_t;

/**
 * \brief Initializes the mutex, in the lock itself, and makes base a lock of
 * it.
 *
 * \param [out] lock The lock.
 * \return Whether it did, which it does but where Zephyr checks its objects
 * and refuses the lock's memory.
 */
bool ebisu_zephyr_lock_init(ebisu_zephyr_lock_t* lock);

/**
 * \brief Done with the mutex, which nothing may hold or use any more: Zephyr's
 * holds nothing to free.
 *
 * \param [in,out] lock The lock.
 */
void ebisu_zephyr_lock_destroy(ebisu_zephyr_lock_t* lock);

/**
 * \brief A logger to Zephyr's logging, under its module "ebisu".
 *
 * Each message is formatted, up to CONFIG_EBISU_ZEPHYR_LOG_LINE bytes, the
 * rest cut, and logged at its level: EBISU_LOG_ERROR with LOG_ERR(),
 * EBISU_LOG_WARNING with LOG_WRN(), EBISU_LOG_INFO with LOG_INF() and
 * EBISU_LOG_DEBUG with LOG_DBG(), and filtered as the module's level,
 * CONFIG_EBISU_LOG_LEVEL, and the backends', have them. They go where
 * Zephyr's log backends send them: the UART, RTT, the network. Needs
 * CONFIG_LOG; without it, messages go nowhere. It has no state, so this one
 * serves everything, from any thread.
 *
 * \return The logger.
 */
ebisu_logger_t* ebisu_zephyr_logger(void);

/**
 * \brief A TCP connection over Zephyr's sockets, without TLS.
 *
 * For TLS over it, with ebisu_mbedtls_socket_t over Zephyr's mbedTLS, or for a
 * server that takes plain TCP, such as the MQTT broker's port without TLS,
 * which kii_enable_insecure_mqtt() connects to. Nothing it sends or receives
 * itself is encrypted or authenticated.
 *
 * It looks the host up with zsock_getaddrinfo(), which takes an address as
 * written as it is, and asks the name servers for a name's IPv4 addresses,
 * then its IPv6 ones, of the families Zephyr is built with, each for as long
 * as CONFIG_NET_SOCKETS_DNS_TIMEOUT. It tries each address in turn, until one
 * takes the connection, connecting without blocking, each within the connect
 * timeout: see ebisu_zephyr_tcp_socket_set_connect_timeout().
 *
 * Its receive and send timeouts are SO_RCVTIMEO and SO_SNDTIMEO, which
 * Zephyr's own stack takes with CONFIG_NET_CONTEXT_RCVTIMEO and
 * CONFIG_NET_CONTEXT_SNDTIMEO. A receive that times out is EBISU_SOCK_FAIL,
 * which recv_timed_out tells from a lost connection, and leaves the connection
 * as it was. A peer that closes the connection is the end of the stream, and
 * one that resets it a failure, as a send to a peer that has gone is.
 * recv_wait waits with zsock_poll().
 *
 * Why an operation failed, its last_error says: a host that didn't resolve,
 * with zsock_getaddrinfo()'s DNS_EAI_ error, an address that refused, a
 * timeout, a peer that has gone, or another failure, each with errno. It also
 * goes to the logger set by ebisu_zephyr_tcp_socket_set_logger(), if any.
 *
 * One serves one connection at a time, from one thread at a time, and is used
 * again for the next once closed. Over Zephyr's own stack or over offloaded
 * sockets, such as a modem's. Initialize with ebisu_zephyr_tcp_socket_init().
 *
 * On Zephyr 3.7, a connection's SYN is sent again CONFIG_NET_TCP_RETRY_COUNT
 * times, 9 by default, CONFIG_NET_TCP_INIT_RETRANSMISSION_TIMEOUT apart, 200
 * ms, without backing off: a connection whose SYN-ACK is lost, and whose
 * server doesn't send it again within those 2 seconds, fails as
 * EBISU_SOCK_ERROR_TIMEOUT then, whatever the connect timeout. A larger
 * CONFIG_NET_TCP_RETRY_COUNT waits longer: up to 37 with the 200 ms, past
 * which the TCP's longest timeout, which grows 1.5 times a try, overflows.
 * From 4.2 on, the SYN backs off, 1.5 times a try.
 */
typedef struct ebisu_zephyr_tcp_socket_t {
    ebisu_socket_t base; /**< \brief What ebisu is given. */
    int _socket; /**< \private The socket, or -1. */
    unsigned int _to_recv; /**< \private */
    unsigned int _to_send; /**< \private */
    unsigned int _to_connect; /**< \private */
    /** \private Whether the last receive failed for its timeout. */
    bool _recv_timed_out;
    /** \private Whether a receive came to the end of the stream, which each
     * one after it returns again. */
    bool _ended;
    /** \private Where diagnostics go, or NULL for nowhere. */
    ebisu_logger_t* _logger;
    /** \private Why the last operation that returned EBISU_SOCK_FAIL failed,
     * for last_error, and more of it. */
    ebisu_sock_error_t _error;
    long _error_detail; /**< \private */
    unsigned int _keepalive_idle; /**< \private */
    unsigned int _keepalive_interval; /**< \private */
    unsigned int _keepalive_count; /**< \private */
    bool _nodelay; /**< \private */
    ebisu_socket_setup_t _setup; /**< \private */
    void* _setup_userdata; /**< \private */
} ebisu_zephyr_tcp_socket_t;

/**
 * \brief Clears the socket, with its timeouts, and makes base a socket of it.
 *
 * \param [out] sock The socket.
 * \param [in] to_recv Receive timeout in seconds, 0 for none. For MQTT, the
 * one given to kmqtt_set_socket() with it.
 * \param [in] to_send Send timeout in seconds, 0 for none. It bounds
 * connecting to each address too, unless
 * ebisu_zephyr_tcp_socket_set_connect_timeout() sets another.
 */
void ebisu_zephyr_tcp_socket_init(ebisu_zephyr_tcp_socket_t* sock, unsigned int to_recv,
        unsigned int to_send);

/**
 * \brief Sets how long connecting to each of the host's addresses may take.
 *
 * Not the lookup, which CONFIG_NET_SOCKETS_DNS_TIMEOUT bounds.
 *
 * \param [out] sock The socket.
 * \param [in] seconds 0 for no bound, which waits for as long as TCP tries.
 */
void ebisu_zephyr_tcp_socket_set_connect_timeout(ebisu_zephyr_tcp_socket_t* sock,
        unsigned int seconds);

/**
 * \brief Sets where the socket's diagnostics go.
 *
 * Why an operation failed, at EBISU_LOG_ERROR: a host that didn't resolve or
 * connect, a send or a receive that failed. A receive that times out isn't
 * one. An option Zephyr refuses, at EBISU_LOG_WARNING. Built with
 * EBISU_NO_LOG, as CONFIG_EBISU_LOG=n builds it, the socket logs nothing.
 *
 * \param [out] sock The socket.
 * \param [in] logger The logger, which has to outlive the socket, or NULL, as
 * the socket starts, for the diagnostics to go nowhere.
 */
void ebisu_zephyr_tcp_socket_set_logger(ebisu_zephyr_tcp_socket_t* sock,
        ebisu_logger_t* logger);

/**
 * \brief Sets whether TCP checks an idle connection is still there.
 *
 * As ebisu_posix_tcp_socket_set_keepalive() describes it: SO_KEEPALIVE,
 * TCP_KEEPIDLE, TCP_KEEPINTVL and TCP_KEEPCNT, from the next connect, which
 * Zephyr's own stack has with CONFIG_NET_TCP_KEEPALIVE. One Zephyr refuses,
 * the socket says so at EBISU_LOG_WARNING, and connects without it.
 *
 * \param [out] sock The socket.
 * \param [in] idle_s Seconds idle before the first probe, or 0 for no
 * keepalive, as the socket starts.
 * \param [in] interval_s Seconds between probes, or 0 for Zephyr's.
 * \param [in] count Probes unanswered before the connection is given up, or
 * 0 for Zephyr's.
 */
void ebisu_zephyr_tcp_socket_set_keepalive(ebisu_zephyr_tcp_socket_t* sock,
        unsigned int idle_s, unsigned int interval_s, unsigned int count);

/**
 * \brief Sets whether what is sent goes at once, with TCP_NODELAY, from the
 * next connect.
 *
 * \param [out] sock The socket.
 * \param [in] nodelay true to send at once.
 */
void ebisu_zephyr_tcp_socket_set_nodelay(ebisu_zephyr_tcp_socket_t* sock, bool nodelay);

/**
 * \brief Sets what sets each connection up with what the setters don't have.
 *
 * It is called at EBISU_SOCKET_STAGE_TCP, with the socket, an int, for the
 * application's zsock_setsockopt(), before it connects, and the address, a
 * struct sockaddr, struct net_sockaddr from Zephyr 4.4 on. See
 * ebisu_socket_setup_t.
 *
 * \param [out] sock The socket.
 * \param [in] setup The callback, or NULL, as the socket starts, for none.
 * \param [in] userdata What setup is given.
 */
void ebisu_zephyr_tcp_socket_set_setup(ebisu_zephyr_tcp_socket_t* sock,
        ebisu_socket_setup_t setup, void* userdata);

/**
 * \brief Clears the socket, sets it up with the options, and makes base a
 * socket of it.
 *
 * As ebisu_zephyr_tcp_socket_init() and each setter with its option.
 * to_connect bounds connecting to each address, not the lookup. Refused
 * where Zephyr's own stack is built without CONFIG_NET_TCP_KEEPALIVE:
 * keepalive_idle.
 *
 * \param [out] sock The socket.
 * \param [in] options The options, which are copied.
 * \return Whether it took them all: if not, the socket isn't to be used, and
 * the logger says which it refused.
 */
bool ebisu_zephyr_tcp_socket_init_options(ebisu_zephyr_tcp_socket_t* sock,
        const ebisu_socket_options_t* options);

/**
 * \brief The most security tags a TLS configuration has.
 */
#define EBISU_ZEPHYR_TLS_MAX_SEC_TAGS 4

/**
 * \brief Whether a TLS configuration can check the server's certificate
 * itself: with a clock, a pin, or a chain without the host's name. Zephyr's
 * TLS sockets hand it the certificates with
 * CONFIG_NET_SOCKETS_TLS_CERT_VERIFY_CALLBACK, from Zephyr 4.2 on, over
 * Zephyr's mbedTLS: not offloaded TLS.
 */
#if defined(CONFIG_NET_SOCKETS_TLS_CERT_VERIFY_CALLBACK) && \
    (defined(ZSOCK_TLS_CERT_VERIFY_CALLBACK) || defined(TLS_CERT_VERIFY_CALLBACK))
#define EBISU_ZEPHYR_TLS_VERIFY_CALLBACK 1
#else
#define EBISU_ZEPHYR_TLS_VERIFY_CALLBACK 0
#endif

/**
 * \brief What the TLS sockets of Zephyr's that a configuration makes share:
 * the credentials, by their security tags, how the server's certificate is
 * checked, and the clock it is checked at the time of.
 *
 * Zephyr's TLS sockets, of CONFIG_NET_SOCKETS_SOCKOPT_TLS, do the TLS: over
 * Zephyr's mbedTLS, or offloaded, to a modem for instance, whichever the
 * board has. The credentials are those Zephyr keeps by security tag, which
 * the application adds with tls_credential_add(), or a modem keeps, or
 * ebisu_zephyr_tls_init_options() adds of the CA certificates it is given.
 * The sockets are the TLS sockets of ebisu_zephyr_tls_socket_t, and those
 * ebisu_zephyr_http_t and ebisu_zephyr_mqtt_t connect.
 *
 * TLS 1.2, as Zephyr's TLS sockets make it, or 1.3 where its mbedTLS has it,
 * with the cipher suites its mbedTLS is built with, which the application
 * sets with CONFIG_MBEDTLS_ options. The server's certificate is checked as
 * mbedTLS checks it: its chain, its name, which the socket sends with
 * TLS_HOSTNAME, and its dates at the system's time, which mbedTLS has with
 * CONFIG_MBEDTLS_HAVE_TIME_DATE, and takes for 1970, before any certificate
 * is valid, until the system's is set. A device without a time of day gives
 * the configuration a clock, as ebisu_zephyr_tls_set_clock() says, which
 * needs EBISU_ZEPHYR_TLS_VERIFY_CALLBACK. With neither a clock nor
 * CONFIG_MBEDTLS_HAVE_TIME_DATE, the dates couldn't be checked, and a
 * connection that checks the certificate, EBISU_TLS_VERIFY_FULL's or
 * EBISU_TLS_VERIFY_CHAIN's, is refused before it connects, with
 * EBISU_SOCK_ERROR_TLS, as the mbedTLS port refuses it. That goes for
 * offloaded TLS, a modem's, too, unless the application says the modem
 * checks the dates, with CONFIG_EBISU_ZEPHYR_TLS_OFFLOAD_CHECKS_DATES, which
 * is the build's: then no connection is refused for it.
 *
 * Initialize with ebisu_zephyr_tls_init() or ebisu_zephyr_tls_init_options().
 */
typedef struct ebisu_zephyr_tls_t {
    sec_tag_t _sec_tags[EBISU_ZEPHYR_TLS_MAX_SEC_TAGS]; /**< \private */
    size_t _sec_tag_count; /**< \private */
    ebisu_tls_verify_t _verify; /**< \private */
    unsigned char _pin[EBISU_TLS_PIN_SIZE]; /**< \private */
    ebisu_clock_t* _clock; /**< \private */
    bool _session_cache; /**< \private */
    /** \private The credential ebisu_zephyr_tls_init_options() added, and its
     * copy of the CA certificates, to delete and free; or NULL. */
    void* _ca;
    sec_tag_t _ca_tag; /**< \private */
} ebisu_zephyr_tls_t;

/**
 * \brief Initializes a configuration of the credentials of security tags,
 * which verifies in full, without a clock, and without session resumption.
 *
 * \param [out] tls The configuration.
 * \param [in] sec_tags The security tags of the CA certificates the server's
 * has to chain to, and of the client's own certificate and key, if the
 * server asks for one, which are copied.
 * \param [in] count How many there are, up to EBISU_ZEPHYR_TLS_MAX_SEC_TAGS.
 * \return Whether it took them: not more than it has room for.
 */
bool ebisu_zephyr_tls_init(ebisu_zephyr_tls_t* tls, const sec_tag_t* sec_tags, size_t count);

/**
 * \brief Sets how the server's certificate is checked.
 *
 * EBISU_TLS_VERIFY_FULL, the default, and EBISU_TLS_VERIFY_NONE, with any
 * TLS sockets; EBISU_TLS_VERIFY_CHAIN and EBISU_TLS_VERIFY_PIN only with
 * EBISU_ZEPHYR_TLS_VERIFY_CALLBACK, the configuration checking them in the
 * verify callback, as the mbedTLS port does. See ebisu_tls_verify_t.
 *
 * \param [out] tls The configuration.
 * \param [in] verify How.
 * \param [in] pin With EBISU_TLS_VERIFY_PIN, the EBISU_TLS_PIN_SIZE bytes of
 * the pin, which are copied; otherwise NULL.
 * \return Whether it took it.
 */
bool ebisu_zephyr_tls_set_verify(ebisu_zephyr_tls_t* tls, ebisu_tls_verify_t verify,
        const unsigned char* pin);

/**
 * \brief Sets the clock the server's certificate is checked at the time of,
 * in place of the system's.
 *
 * In the verify callback, as the mbedTLS port checks it: only with
 * EBISU_ZEPHYR_TLS_VERIFY_CALLBACK. A certificate not valid yet, at a time
 * the clock took for exact, has the clock forget it, as the mbedTLS port does.
 *
 * \param [out] tls The configuration.
 * \param [in] clock The clock, which has to outlive the configuration, or
 * NULL for the system's time, as without.
 * \return Whether it took it.
 */
bool ebisu_zephyr_tls_set_clock(ebisu_zephyr_tls_t* tls, ebisu_clock_t* clock);

/**
 * \brief Sets whether a connection resumes the session of the last one to
 * the same server, with Zephyr's TLS session cache, TLS_SESSION_CACHE, of
 * CONFIG_NET_SOCKETS_TLS_MAX_CLIENT_SESSION_COUNT sessions, kept for as long
 * as Zephyr keeps them. A resumed session checks no certificate.
 *
 * \param [out] tls The configuration.
 * \param [in] resume Whether, which it doesn't, as it starts.
 */
void ebisu_zephyr_tls_set_session_resume(ebisu_zephyr_tls_t* tls, bool resume);

/**
 * \brief Initializes a configuration from TLS options.
 *
 * The options' CA certificates, PEM or DER in memory, are copied, and added
 * to Zephyr's credentials, with tls_credential_add(), under the first
 * security tag from CONFIG_EBISU_ZEPHYR_TLS_SEC_TAG on that has none, which
 * ebisu_zephyr_tls_free() deletes. Without them, the configuration has none,
 * and a connection fails the server's certificate. As
 * ebisu_zephyr_tls_set_verify(), ebisu_zephyr_tls_set_clock() and
 * ebisu_zephyr_tls_set_session_resume() with their options. Refused: ca_file,
 * which Zephyr's credentials don't take, session_lifetime, which Zephyr's
 * cache has none of, and, without EBISU_ZEPHYR_TLS_VERIFY_CALLBACK, the
 * verify of EBISU_TLS_VERIFY_CHAIN and EBISU_TLS_VERIFY_PIN, and clock.
 * to_handshake and system it takes and ignores: a TLS socket of Zephyr's
 * connects and makes its handshake in one call, which
 * CONFIG_NET_SOCKETS_CONNECT_TIMEOUT bounds, and its handshake
 * CONFIG_NET_SOCKETS_TLS_CONNECT_TIMEOUT where Zephyr has it, from 4.4 on,
 * and CONFIG_NET_SOCKETS_CONNECT_TIMEOUT before.
 *
 * \param [out] tls The configuration.
 * \param [in] options The options, which aren't kept.
 * \param [out] out_error tls_credential_add()'s error when adding the CA
 * certificates failed, or 0. NULL for none.
 * \return Whether it took them: if not, the configuration holds nothing to
 * free, and a refused option is said to the options' logger.
 */
bool ebisu_zephyr_tls_init_options(ebisu_zephyr_tls_t* tls, const ebisu_tls_options_t* options,
        int* out_error);

/**
 * \brief Deletes the credential ebisu_zephyr_tls_init_options() added, and
 * frees its copy, which no connection may use any more.
 *
 * \param [in,out] tls The configuration.
 */
void ebisu_zephyr_tls_free(ebisu_zephyr_tls_t* tls);

/**
 * \brief A connection over a TLS socket of Zephyr's.
 *
 * It looks the host up and connects as ebisu_zephyr_tcp_socket_t does, with
 * the same options, to each address in turn, but for the connect timeout: a
 * TLS socket of Zephyr's connects, and makes its handshake, blocking, for as
 * long as Zephyr's settings say, as ebisu_zephyr_tls_init_options() says.
 * The handshake checks the server's certificate as the configuration says,
 * and its host's name, which it sends with TLS_HOSTNAME. Its last_error says
 * EBISU_SOCK_ERROR_VERIFY for a certificate refused, with mbedTLS's verify
 * flags where the configuration checked it itself, and EBISU_SOCK_ERROR_TLS
 * for a handshake that failed otherwise, with errno: Zephyr's TLS sockets say
 * ECONNABORTED for both where they check it themselves.
 *
 * At EBISU_SOCKET_STAGE_TCP, the setup callback is given the TLS socket, an
 * int, before the port sets its TLS options; at EBISU_SOCKET_STAGE_TLS, the
 * same socket once they are set, for the application's own of SOL_TLS, such
 * as TLS_CIPHERSUITE_LIST or TLS_ALPN_LIST.
 *
 * Initialize with ebisu_zephyr_tls_socket_init() or
 * ebisu_zephyr_tls_socket_init_options().
 */
typedef struct ebisu_zephyr_tls_socket_t {
    ebisu_socket_t base; /**< \brief What ebisu is given. */
    /** \private What it connects as, its socket, timeouts and errors. */
    ebisu_zephyr_tcp_socket_t _tcp;
    const ebisu_zephyr_tls_t* _tls; /**< \private */
    char _cipher[48]; /**< \private */
} ebisu_zephyr_tls_socket_t;

/**
 * \brief Clears the socket, of the configuration, with its timeouts, and
 * makes base a socket of it.
 *
 * \param [out] sock The socket.
 * \param [in] tls The configuration, which has to outlive the socket.
 * \param [in] to_recv Receive timeout in seconds, 0 for none.
 * \param [in] to_send Send timeout in seconds, 0 for none.
 */
void ebisu_zephyr_tls_socket_init(ebisu_zephyr_tls_socket_t* sock,
        const ebisu_zephyr_tls_t* tls, unsigned int to_recv, unsigned int to_send);

/**
 * \brief Clears the socket, of the configuration, sets it up with the options,
 * and makes base a socket of it.
 *
 * As ebisu_zephyr_tcp_socket_init_options() has them, to_connect but for the
 * TLS, as ebisu_zephyr_tls_socket_t says, and the setup at both stages.
 *
 * \param [out] sock The socket.
 * \param [in] tls The configuration, which has to outlive the socket.
 * \param [in] options The options, which are copied.
 * \return Whether it took them all.
 */
bool ebisu_zephyr_tls_socket_init_options(ebisu_zephyr_tls_socket_t* sock,
        const ebisu_zephyr_tls_t* tls, const ebisu_socket_options_t* options);

/**
 * \brief Sets where the socket's diagnostics go, as
 * ebisu_zephyr_tcp_socket_set_logger() does.
 *
 * \param [out] sock The socket.
 * \param [in] logger The logger, or NULL.
 */
void ebisu_zephyr_tls_socket_set_logger(ebisu_zephyr_tls_socket_t* sock,
        ebisu_logger_t* logger);

/**
 * \brief The TLS version the connection open negotiated: "TLS", as Zephyr's
 * TLS sockets don't say which.
 *
 * \param [in] sock The socket.
 * \return The version, or NULL without a connection.
 */
const char* ebisu_zephyr_tls_socket_get_protocol(const ebisu_zephyr_tls_socket_t* sock);

/**
 * \brief The cipher suite the connection open negotiated, as
 * TLS_CIPHERSUITE_USED gives it: its IANA number, as "0xC02F".
 *
 * \param [in] sock The socket.
 * \return The suite, or NULL without a connection, or where the TLS sockets
 * don't say.
 */
const char* ebisu_zephyr_tls_socket_get_cipher(const ebisu_zephyr_tls_socket_t* sock);

/**
 * \brief The name servers on Zephyr, for platform's DNS probe.
 *
 * Zephyr's DNS resolver does the lookups, with CONFIG_DNS_RESOLVER: this is
 * only what the probe needs to ask whether its servers answer first. The
 * servers are those of the resolver's default context, as
 * CONFIG_DNS_SERVER1 and those after it, DHCPv4, DHCPv6, RA's RDNSS or
 * dns_resolve_reconfigure() set them, but for mDNS's and LLMNR's, in the
 * order the context has them: the resolver asks them all at once. An IPv6
 * server has its scope as the context has it. Without CONFIG_DNS_RESOLVER, or
 * over offloaded sockets that look hosts up themselves, there are none.
 *
 * A server is asked over a UDP socket of Zephyr's. Zephyr tells such a socket
 * nothing of ICMP's port unreachable, so a server nothing listens on doesn't
 * answer in time, rather than refuse, and no server answering is DNS_EAI_AGAIN,
 * as zsock_getaddrinfo() fails a lookup then, and as
 * ebisu_zephyr_tcp_socket_t's last_error has it.
 *
 * They have no state, so this serves everything, from any thread.
 *
 * \return The name servers.
 */
ebisu_dns_t* ebisu_zephyr_dns(void);

#ifdef __cplusplus
}
#endif

#endif /* EBISU_ZEPHYR_H */
/* vim:set ts=4 sts=4 sw=4 et fenc=UTF-8 ff=unix: */
