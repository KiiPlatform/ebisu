/* What the Zephyr port's files share: the names of Zephyr's sockets, which
   Zephyr 4.4 moved into a namespace of their own, NET_AF_INET for AF_INET,
   struct net_sockaddr for struct sockaddr, ZSOCK_SO_RCVTIMEO for SO_RCVTIMEO,
   and what connects a socket, plain or over Zephyr's TLS. Private to the
   port. */
#ifndef EBISU_ZEPHYR_IMPL_H
#define EBISU_ZEPHYR_IMPL_H

#include "ebisu_zephyr.h"

#include <stdbool.h>
#include <stdint.h>

#include <zephyr/kernel.h>
#include <zephyr/net/socket.h>
#include <zephyr/sys/byteorder.h>

/* Zephyr 4.4's names, from the release that made them on, and those before. */
#ifdef NET_AF_INET
#define EBISU_Z_AF_UNSPEC NET_AF_UNSPEC
#define EBISU_Z_AF_INET NET_AF_INET
#define EBISU_Z_AF_INET6 NET_AF_INET6
#define EBISU_Z_SOCK_STREAM NET_SOCK_STREAM
#define EBISU_Z_SOCK_DGRAM NET_SOCK_DGRAM
#define EBISU_Z_IPPROTO_TCP NET_IPPROTO_TCP
#define EBISU_Z_IPPROTO_UDP NET_IPPROTO_UDP
#define EBISU_Z_IPPROTO_TLS_1_2 NET_IPPROTO_TLS_1_2
typedef struct net_sockaddr ebisu_z_sockaddr_t;
typedef struct net_sockaddr_in ebisu_z_sockaddr_in_t;
typedef struct net_sockaddr_in6 ebisu_z_sockaddr_in6_t;
typedef net_socklen_t ebisu_z_socklen_t;
#else
#define EBISU_Z_AF_UNSPEC AF_UNSPEC
#define EBISU_Z_AF_INET AF_INET
#define EBISU_Z_AF_INET6 AF_INET6
#define EBISU_Z_SOCK_STREAM SOCK_STREAM
#define EBISU_Z_SOCK_DGRAM SOCK_DGRAM
#define EBISU_Z_IPPROTO_TCP IPPROTO_TCP
#define EBISU_Z_IPPROTO_UDP IPPROTO_UDP
#define EBISU_Z_IPPROTO_TLS_1_2 IPPROTO_TLS_1_2
typedef struct sockaddr ebisu_z_sockaddr_t;
typedef struct sockaddr_in ebisu_z_sockaddr_in_t;
typedef struct sockaddr_in6 ebisu_z_sockaddr_in6_t;
typedef socklen_t ebisu_z_socklen_t;
#endif

#ifdef ZSOCK_SO_RCVTIMEO
#define EBISU_Z_SOL_SOCKET ZSOCK_SOL_SOCKET
#define EBISU_Z_SO_ERROR ZSOCK_SO_ERROR
#define EBISU_Z_SO_KEEPALIVE ZSOCK_SO_KEEPALIVE
#define EBISU_Z_SO_RCVTIMEO ZSOCK_SO_RCVTIMEO
#define EBISU_Z_SO_SNDTIMEO ZSOCK_SO_SNDTIMEO
#define EBISU_Z_TCP_NODELAY ZSOCK_TCP_NODELAY
#define EBISU_Z_TCP_KEEPIDLE ZSOCK_TCP_KEEPIDLE
#define EBISU_Z_TCP_KEEPINTVL ZSOCK_TCP_KEEPINTVL
#define EBISU_Z_TCP_KEEPCNT ZSOCK_TCP_KEEPCNT
#define EBISU_Z_SOL_TLS ZSOCK_SOL_TLS
#define EBISU_Z_TLS_SEC_TAG_LIST ZSOCK_TLS_SEC_TAG_LIST
#define EBISU_Z_TLS_HOSTNAME ZSOCK_TLS_HOSTNAME
#define EBISU_Z_TLS_PEER_VERIFY ZSOCK_TLS_PEER_VERIFY
#define EBISU_Z_TLS_PEER_VERIFY_NONE ZSOCK_TLS_PEER_VERIFY_NONE
#define EBISU_Z_TLS_PEER_VERIFY_REQUIRED ZSOCK_TLS_PEER_VERIFY_REQUIRED
#define EBISU_Z_TLS_CIPHERSUITE_USED ZSOCK_TLS_CIPHERSUITE_USED
#define EBISU_Z_TLS_SESSION_CACHE ZSOCK_TLS_SESSION_CACHE
#define EBISU_Z_TLS_SESSION_CACHE_ENABLED ZSOCK_TLS_SESSION_CACHE_ENABLED
#define EBISU_Z_TLS_SESSION_CACHE_DISABLED ZSOCK_TLS_SESSION_CACHE_DISABLED
#define EBISU_Z_TLS_CERT_VERIFY_CALLBACK ZSOCK_TLS_CERT_VERIFY_CALLBACK
typedef struct zsock_tls_cert_verify_cb ebisu_z_tls_cert_verify_cb_t;
#define EBISU_Z_SHUT_RDWR ZSOCK_SHUT_RDWR
#else
#define EBISU_Z_SOL_SOCKET SOL_SOCKET
#define EBISU_Z_SO_ERROR SO_ERROR
#define EBISU_Z_SO_KEEPALIVE SO_KEEPALIVE
#define EBISU_Z_SO_RCVTIMEO SO_RCVTIMEO
#define EBISU_Z_SO_SNDTIMEO SO_SNDTIMEO
#define EBISU_Z_TCP_NODELAY TCP_NODELAY
#define EBISU_Z_TCP_KEEPIDLE TCP_KEEPIDLE
#define EBISU_Z_TCP_KEEPINTVL TCP_KEEPINTVL
#define EBISU_Z_TCP_KEEPCNT TCP_KEEPCNT
#define EBISU_Z_SOL_TLS SOL_TLS
#define EBISU_Z_TLS_SEC_TAG_LIST TLS_SEC_TAG_LIST
#define EBISU_Z_TLS_HOSTNAME TLS_HOSTNAME
#define EBISU_Z_TLS_PEER_VERIFY TLS_PEER_VERIFY
#define EBISU_Z_TLS_PEER_VERIFY_NONE TLS_PEER_VERIFY_NONE
#define EBISU_Z_TLS_PEER_VERIFY_REQUIRED TLS_PEER_VERIFY_REQUIRED
#define EBISU_Z_TLS_CIPHERSUITE_USED TLS_CIPHERSUITE_USED
#define EBISU_Z_TLS_SESSION_CACHE TLS_SESSION_CACHE
#define EBISU_Z_TLS_SESSION_CACHE_ENABLED TLS_SESSION_CACHE_ENABLED
#define EBISU_Z_TLS_SESSION_CACHE_DISABLED TLS_SESSION_CACHE_DISABLED
/* Zephyr 4.2 and 4.3's, before the names had ZSOCK_. */
#if defined(TLS_CERT_VERIFY_CALLBACK)
#define EBISU_Z_TLS_CERT_VERIFY_CALLBACK TLS_CERT_VERIFY_CALLBACK
typedef struct tls_cert_verify_cb ebisu_z_tls_cert_verify_cb_t;
#endif
#define EBISU_Z_SHUT_RDWR ZSOCK_SHUT_RDWR
#endif

/* fcntl()'s, which Zephyr has as ZVFS_'s from 4.1 on, and as POSIX's before. */
#ifdef ZVFS_O_NONBLOCK
#define EBISU_Z_F_GETFL ZVFS_F_GETFL
#define EBISU_Z_F_SETFL ZVFS_F_SETFL
#define EBISU_Z_O_NONBLOCK ZVFS_O_NONBLOCK
#else
#include <zephyr/posix/fcntl.h>
#define EBISU_Z_F_GETFL F_GETFL
#define EBISU_Z_F_SETFL F_SETFL
#define EBISU_Z_O_NONBLOCK O_NONBLOCK
#endif

/* A socket's address, of either family. */
/* sendmsg()'s header, which the MQTT library's transport takes. */
#ifdef NET_AF_INET
typedef struct net_msghdr ebisu_z_msghdr_t;
#else
typedef struct msghdr ebisu_z_msghdr_t;
#endif

typedef union ebisu_z_addr_t {
    ebisu_z_sockaddr_t sa;
    ebisu_z_sockaddr_in_t in;
    ebisu_z_sockaddr_in6_t in6;
} ebisu_z_addr_t;

#ifdef EBISU_NO_LOG
/* Built without logging, a diagnostic is left out, its message too, and its
   arguments aren't evaluated. */
#define ebisu_z_log(logger, level, ...) ((void)0)
#else
/* Sends a diagnostic to logger. Without one, it goes nowhere. */
#define ebisu_z_log(logger, level, ...) ebisu_log((logger), (level), __VA_ARGS__)
#endif

/* Waits up to timeout_ms, or for ever with a negative one, for the socket to
   be readable, or writable, either way. Whether it was: 1, 0 for not in time,
   or -1 for a failure, which errno says. */
int ebisu_z_wait(int s, bool for_write, int64_t timeout_ms);

/* What the verify callback is given for a connection: the configuration, and
   what it found wrong with the server's certificate. */
typedef struct ebisu_z_verify_t {
    const ebisu_zephyr_tls_t* tls;
    /* The flags of the certificate it refused, mbedTLS's, or 0. */
    uint32_t flags;
    /* Whether the clock's time was exact as the handshake began. */
    bool time_exact;
} ebisu_z_verify_t;

/* Begins a handshake's: reads whether the clock's time is exact. */
void ebisu_z_verify_begin(ebisu_z_verify_t* verified, const ebisu_zephyr_tls_t* tls);

/* Whether the callback refused the certificate, which it logs, and, of one not
   valid yet at a time the clock took for exact, has the clock forget it. */
bool ebisu_z_verify_refused(const ebisu_z_verify_t* verified, ebisu_logger_t* logger,
        const char* host);

#if EBISU_ZEPHYR_TLS_VERIFY_CALLBACK
/* The verify callback, as mbedtls_ssl_conf_verify() takes it, whose context
   is an ebisu_z_verify_t. */
void* ebisu_z_tls_verify_callback(void);
#endif

/* What connects a socket: the setup callback's, the timeouts and the TCP
   options, and the TLS configuration, or NULL for plain TCP. */
typedef struct ebisu_z_connect_t {
    const ebisu_zephyr_tls_t* tls;
    unsigned int to_recv;
    unsigned int to_send;
    unsigned int to_connect;
    unsigned int keepalive_idle;
    unsigned int keepalive_interval;
    unsigned int keepalive_count;
    bool nodelay;
    ebisu_logger_t* logger;
    ebisu_socket_setup_t setup;
    void* setup_userdata;
    /* A time at which connecting gives up, by k_uptime_get(), or 0 for
       none but to_connect's. */
    int64_t deadline;
} ebisu_z_connect_t;

/* Connects to host's addresses in turn, until one takes the connection, over
   Zephyr's TLS with c->tls, whose handshake connecting makes. The socket, or
   -1 with why not in *out_error and *out_detail, which it has logged. */
int ebisu_z_connect(const ebisu_z_connect_t* c, const char* host, uint16_t port,
        ebisu_sock_error_t* out_error, long* out_detail);

/* What errno is, after a send or a receive on a connection made. */
ebisu_sock_error_t ebisu_z_io_error(int err);

#endif /* EBISU_ZEPHYR_IMPL_H */
/* vim:set ts=4 sts=4 sw=4 et fenc=UTF-8 ff=unix: */
