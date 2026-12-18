/* Sockets of plain TCP and of Zephyr's TLS, and what connects them. */

#include "ebisu_zephyr.h"
#include "ebisu_zephyr_impl.h"

#include <ebisu_object.h>

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/net/dns_resolve.h>
#include <zephyr/net/socket.h>

#if defined(CONFIG_NET_NATIVE_TCP) && \
    (!defined(CONFIG_NET_CONTEXT_RCVTIMEO) || !defined(CONFIG_NET_CONTEXT_SNDTIMEO))
#error "ebisu's Zephyr sockets have timeouts: set CONFIG_NET_CONTEXT_RCVTIMEO and CONFIG_NET_CONTEXT_SNDTIMEO."
#endif

int ebisu_z_wait(int s, bool for_write, int64_t timeout_ms)
{
    struct zsock_pollfd p;
    int ret;
    p.fd = s;
    p.events = for_write ? ZSOCK_POLLOUT : ZSOCK_POLLIN;
    p.revents = 0;
    ret = zsock_poll(&p, 1, timeout_ms < 0 ? -1 :
            timeout_ms > INT_MAX ? INT_MAX : (int)timeout_ms);
    return ret > 0 ? 1 : ret;
}

ebisu_sock_error_t ebisu_z_io_error(int err)
{
    if (err == EAGAIN || err == EWOULDBLOCK || err == ETIMEDOUT) {
        /* The socket's timeout, as it blocks. */
        return EBISU_SOCK_ERROR_TIMEOUT;
    }
    if (err == EPIPE || err == ECONNRESET || err == ENOTCONN || err == ECONNABORTED) {
        return EBISU_SOCK_ERROR_CLOSED;
    }
    return EBISU_SOCK_ERROR_OTHER;
}

/* Sets a socket's receive or send timeout, in seconds, 0 for none. */
static void set_timeout(int s, int option, unsigned int seconds)
{
    struct zsock_timeval tv;
    tv.tv_sec = (long)seconds;
    tv.tv_usec = 0;
    (void)zsock_setsockopt(s, EBISU_Z_SOL_SOCKET, option, &tv, sizeof(tv));
}

static void set_non_blocking(int s, bool non_blocking)
{
    int flags = zsock_fcntl(s, EBISU_Z_F_GETFL, 0);
    if (flags < 0) {
        flags = 0;
    }
    (void)zsock_fcntl(s, EBISU_Z_F_SETFL,
            non_blocking ? (flags | EBISU_Z_O_NONBLOCK) : (flags & ~EBISU_Z_O_NONBLOCK));
}

static void set_int_option(int s, int level, int option, const char* name, int value,
        ebisu_logger_t* logger)
{
    if (zsock_setsockopt(s, level, option, &value, sizeof(value)) != 0) {
        int err = errno;
        (void)err;
        (void)name;
        ebisu_z_log(logger, EBISU_LOG_WARNING, "%s %d refused: errno=%d; connecting without it",
                name, value, err);
    }
}

/* What a connection made is set to: its timeouts, keepalive and TCP_NODELAY. */
static void set_options(const ebisu_z_connect_t* c, int s)
{
    set_timeout(s, EBISU_Z_SO_RCVTIMEO, c->to_recv);
    set_timeout(s, EBISU_Z_SO_SNDTIMEO, c->to_send);
    if (c->keepalive_idle > 0) {
        set_int_option(s, EBISU_Z_SOL_SOCKET, EBISU_Z_SO_KEEPALIVE, "SO_KEEPALIVE", 1,
                c->logger);
        set_int_option(s, EBISU_Z_IPPROTO_TCP, EBISU_Z_TCP_KEEPIDLE, "TCP_KEEPIDLE",
                (int)c->keepalive_idle, c->logger);
        if (c->keepalive_interval > 0) {
            set_int_option(s, EBISU_Z_IPPROTO_TCP, EBISU_Z_TCP_KEEPINTVL, "TCP_KEEPINTVL",
                    (int)c->keepalive_interval, c->logger);
        }
        if (c->keepalive_count > 0) {
            set_int_option(s, EBISU_Z_IPPROTO_TCP, EBISU_Z_TCP_KEEPCNT, "TCP_KEEPCNT",
                    (int)c->keepalive_count, c->logger);
        }
    }
    if (c->nodelay) {
        set_int_option(s, EBISU_Z_IPPROTO_TCP, EBISU_Z_TCP_NODELAY, "TCP_NODELAY", 1, c->logger);
    }
}

/* Sets an option of SOL_TLS. Whether the socket took it; if not, which, in
   *out_refused, and errno says why. */
static bool set_tls_option(int s, int option, const char* name, const void* value,
        size_t size, const char** out_refused)
{
    if (zsock_setsockopt(s, EBISU_Z_SOL_TLS, option, value, (ebisu_z_socklen_t)size) != 0) {
        *out_refused = name;
        return false;
    }
    return true;
}

/* The TLS options of the configuration, on the TLS socket s, for host, with
   the verify callback's state of the connection: whether they were taken;
   otherwise *out_refused is the one refused, and errno says why. */
static bool set_tls_options(const ebisu_zephyr_tls_t* tls, int s, const char* host,
        ebisu_z_verify_t* verified, const char** out_refused)
{
    int verify = tls->_verify == EBISU_TLS_VERIFY_NONE ?
        EBISU_Z_TLS_PEER_VERIFY_NONE : EBISU_Z_TLS_PEER_VERIFY_REQUIRED;
    if (tls->_sec_tag_count > 0 && !set_tls_option(s, EBISU_Z_TLS_SEC_TAG_LIST,
                "TLS_SEC_TAG_LIST", tls->_sec_tags, tls->_sec_tag_count * sizeof(sec_tag_t),
                out_refused)) {
        return false;
    }
    /* Sent for SNI, and checked against the certificate, but by the verify
       callback, which checks it as the configuration says. */
    if (!set_tls_option(s, EBISU_Z_TLS_HOSTNAME, "TLS_HOSTNAME", host, strlen(host) + 1,
                out_refused) ||
            !set_tls_option(s, EBISU_Z_TLS_PEER_VERIFY, "TLS_PEER_VERIFY", &verify,
                sizeof(verify), out_refused)) {
        return false;
    }
#if EBISU_ZEPHYR_TLS_VERIFY_CALLBACK
    /* Always, for what it found wrong with the certificate, which Zephyr's
       TLS sockets don't say otherwise. */
    {
        ebisu_z_tls_cert_verify_cb_t cb;
        cb.cb = ebisu_z_tls_verify_callback();
        cb.ctx = verified;
        if (!set_tls_option(s, EBISU_Z_TLS_CERT_VERIFY_CALLBACK, "TLS_CERT_VERIFY_CALLBACK", &cb,
                    sizeof(cb), out_refused)) {
            return false;
        }
    }
#else
    (void)verified;
#endif
    if (tls->_session_cache) {
        int cache = EBISU_Z_TLS_SESSION_CACHE_ENABLED;
        if (!set_tls_option(s, EBISU_Z_TLS_SESSION_CACHE, "TLS_SESSION_CACHE", &cache,
                    sizeof(cache), out_refused)) {
            return false;
        }
    }
    return true;
}

/* Calls the setup at a stage, with the socket and the address. Whether it
   goes on. */
static bool call_setup(const ebisu_z_connect_t* c, ebisu_socket_stage_t stage, int s,
        const char* host, uint16_t port, const ebisu_z_sockaddr_t* address, size_t size)
{
    int native = s;
    ebisu_socket_setup_info_t info;
    if (c->setup == NULL) {
        return true;
    }
    info.stage = stage;
    info.host = host;
    info.port = port;
    info.native = &native;
    info.address = address;
    info.address_size = address != NULL ? size : 0;
    return c->setup(&info, c->setup_userdata);
}

/* How long connecting to an address may wait: to_connect, or less before the
   deadline, or -1 for ever. Whether there is any left. */
static bool connect_wait(const ebisu_z_connect_t* c, int64_t* out_ms)
{
    int64_t ms = c->to_connect == 0 ? -1 : (int64_t)c->to_connect * 1000;
    if (c->deadline != 0) {
        int64_t left = c->deadline - k_uptime_get();
        if (left <= 0) {
            return false;
        }
        if (ms < 0 || left < ms) {
            ms = left;
        }
    }
    *out_ms = ms;
    return true;
}

/* How long one poll() of a connect's wait waits, at most. Zephyr's TCP, before
   4.5, resets the connect's semaphore when the peer refuses the connection,
   which wakes a poll() that waits on it but leaves it at 0: one that has
   looked at the socket's error just before and waits on it just after sleeps
   for its whole timeout. The next one sees the error. */
#define CONNECT_POLL_MS 100

/* Waits for a non-blocking connect, for timeout_ms or, -1, for ever, in polls
   of CONNECT_POLL_MS. As ebisu_z_wait(). */
static int wait_connected(int s, int64_t timeout_ms)
{
    int64_t end = k_uptime_get() + timeout_ms;
    for (;;) {
        int64_t left = timeout_ms < 0 ? CONNECT_POLL_MS : end - k_uptime_get();
        int ready = ebisu_z_wait(s, true, left <= 0 ? 0 :
                left < CONNECT_POLL_MS ? left : CONNECT_POLL_MS);
        if (ready != 0 || (timeout_ms >= 0 && left <= CONNECT_POLL_MS)) {
            return ready;
        }
    }
}

/* Connects to an address of host's. The socket, or -1 with why not. */
static int connect_to(const ebisu_z_connect_t* c, const ebisu_z_sockaddr_t* address,
        size_t address_size, const char* host, uint16_t port, ebisu_sock_error_t* out_error,
        long* out_detail)
{
    int64_t wait_ms = 0;
    int err = 0;
    int s = zsock_socket(address->sa_family, EBISU_Z_SOCK_STREAM,
            c->tls != NULL ? EBISU_Z_IPPROTO_TLS_1_2 : EBISU_Z_IPPROTO_TCP);
    if (s < 0) {
        *out_error = EBISU_SOCK_ERROR_OTHER;
        *out_detail = errno;
        return -1;
    }
    if (!call_setup(c, EBISU_SOCKET_STAGE_TCP, s, host, port, address, address_size)) {
        *out_error = EBISU_SOCK_ERROR_SETUP;
        *out_detail = 0;
        (void)zsock_close(s);
        return -1;
    }
    if (c->tls != NULL) {
        ebisu_z_verify_t verified;
        const char* refused = NULL;
        ebisu_z_verify_begin(&verified, c->tls);
        if (!set_tls_options(c->tls, s, host, &verified, &refused)) {
            *out_error = EBISU_SOCK_ERROR_TLS;
            *out_detail = errno;
            ebisu_z_log(c->logger, EBISU_LOG_ERROR, "the TLS socket refused %s: errno=%ld",
                    refused, *out_detail);
            (void)zsock_close(s);
            return -1;
        }
        if (!call_setup(c, EBISU_SOCKET_STAGE_TLS, s, host, port, NULL, 0)) {
            *out_error = EBISU_SOCK_ERROR_SETUP;
            *out_detail = 0;
            (void)zsock_close(s);
            return -1;
        }
        /* Blocking, the handshake too, as Zephyr's TLS sockets connect, for
           as long as its settings say. */
        if (zsock_connect(s, address, (ebisu_z_socklen_t)address_size) != 0) {
            err = errno;
            /* The certificate refused, as the verify callback found it. */
            if (ebisu_z_verify_refused(&verified, c->logger, host)) {
                *out_error = EBISU_SOCK_ERROR_VERIFY;
                *out_detail = (long)verified.flags;
                (void)zsock_close(s);
                return -1;
            }
            /* The connection or the handshake: Zephyr's TLS sockets say which
               only by errno, ECONNABORTED for a handshake that failed. */
            *out_error = err == ECONNABORTED ? EBISU_SOCK_ERROR_TLS :
                err == ETIMEDOUT || err == EAGAIN ? EBISU_SOCK_ERROR_TIMEOUT :
                EBISU_SOCK_ERROR_CONNECT;
            *out_detail = err;
            (void)zsock_close(s);
            return -1;
        }
        if (c->tls->_verify == EBISU_TLS_VERIFY_NONE) {
            ebisu_z_log(c->logger, EBISU_LOG_WARNING,
                    "connected to %s without verifying its certificate.", host);
        }
        set_options(c, s);
        return s;
    }
    if (!connect_wait(c, &wait_ms)) {
        *out_error = EBISU_SOCK_ERROR_TIMEOUT;
        *out_detail = 0;
        (void)zsock_close(s);
        return -1;
    }
    set_non_blocking(s, true);
    if (zsock_connect(s, address, (ebisu_z_socklen_t)address_size) != 0) {
        err = errno;
        if (err == EINPROGRESS) {
            int ready = wait_connected(s, wait_ms);
            if (ready == 0) {
                err = ETIMEDOUT;
            } else if (ready < 0) {
                err = errno;
            } else {
                ebisu_z_socklen_t len = sizeof(err);
                if (zsock_getsockopt(s, EBISU_Z_SOL_SOCKET, EBISU_Z_SO_ERROR, &err, &len) != 0) {
                    err = errno;
                }
            }
        }
    }
    if (err == 0) {
        /* Connected, as the connection has a peer. Zephyr 3.7's TCP has a
           connection the peer refused before connect returns connected,
           and one it refused after, SO_ERROR may not say. */
        ebisu_z_addr_t peer;
        ebisu_z_socklen_t len = sizeof(peer);
        if (zsock_getpeername(s, &peer.sa, &len) != 0) {
            err = ECONNREFUSED;
        }
    }
    if (err != 0) {
        *out_error = err == ETIMEDOUT ? EBISU_SOCK_ERROR_TIMEOUT : EBISU_SOCK_ERROR_CONNECT;
        *out_detail = err;
        (void)zsock_close(s);
        return -1;
    }
    set_non_blocking(s, false);
    set_options(c, s);
    return s;
}

/* The port in decimal, as zsock_getaddrinfo() takes it. */
static void format_port(uint16_t port, char out[6])
{
    snprintf(out, 6, "%u", (unsigned int)port);
}

/* Whether a TLS connection would have its certificates' dates go unchecked:
   checked as a whole, with a chain's or the host's too, but neither at a
   clock's time, which the verify callback takes, nor at the system's, which
   Zephyr's mbedTLS has only with CONFIG_MBEDTLS_HAVE_TIME_DATE. With it, a
   system with no time set has its mbedTLS find each certificate not yet
   valid, as of 1970. Offloaded TLS, as a modem's, is taken to check them
   only if the application says so, with
   CONFIG_EBISU_ZEPHYR_TLS_OFFLOAD_CHECKS_DATES. */
static bool dates_unchecked(const ebisu_zephyr_tls_t* tls)
{
#if !defined(CONFIG_MBEDTLS_HAVE_TIME_DATE) && \
    !defined(CONFIG_EBISU_ZEPHYR_TLS_OFFLOAD_CHECKS_DATES)
    return tls->_clock == NULL &&
        (tls->_verify == EBISU_TLS_VERIFY_FULL || tls->_verify == EBISU_TLS_VERIFY_CHAIN);
#else
    (void)tls;
    return false;
#endif
}

int ebisu_z_connect(const ebisu_z_connect_t* c, const char* host, uint16_t port,
        ebisu_sock_error_t* out_error, long* out_detail)
{
    struct zsock_addrinfo hints;
    struct zsock_addrinfo* results = NULL;
    struct zsock_addrinfo* address;
    char service[6];
    int ret;
    int s = -1;
    *out_error = EBISU_SOCK_ERROR_NONE;
    *out_detail = 0;
    /* Refused rather than connected unchecked, as ebisu's mbedTLS port
       refuses. */
    if (c->tls != NULL && dates_unchecked(c->tls)) {
        *out_error = EBISU_SOCK_ERROR_TLS;
        ebisu_z_log(c->logger, EBISU_LOG_ERROR,
                "no clock to check the certificate of %s at, and no time of the system's", host);
        return -1;
    }
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = EBISU_Z_AF_UNSPEC;
    hints.ai_socktype = EBISU_Z_SOCK_STREAM;
    format_port(port, service);
    /* An address as written is taken as it is; a name, each family Zephyr is
       built with is asked for in turn, each for CONFIG_NET_SOCKETS_DNS_TIMEOUT
       at the most. */
    ret = zsock_getaddrinfo(host, service, &hints, &results);
    if (ret != 0 || results == NULL) {
        *out_error = EBISU_SOCK_ERROR_DNS;
        *out_detail = ret;
        ebisu_z_log(c->logger, EBISU_LOG_ERROR, "failed to look up %s: %d", host, ret);
        return -1;
    }
    for (address = results; address != NULL; address = address->ai_next) {
        s = connect_to(c, address->ai_addr, address->ai_addrlen, host, port, out_error,
                out_detail);
        if (s >= 0 || *out_error == EBISU_SOCK_ERROR_SETUP) {
            break;
        }
        if (c->deadline != 0 && k_uptime_get() >= c->deadline) {
            break;
        }
    }
    zsock_freeaddrinfo(results);
    if (s >= 0) {
        *out_error = EBISU_SOCK_ERROR_NONE;
        *out_detail = 0;
        return s;
    }
    if (*out_error == EBISU_SOCK_ERROR_VERIFY) {
        /* Said already, as the verify callback found it. */
    } else if (*out_error == EBISU_SOCK_ERROR_SETUP) {
        ebisu_z_log(c->logger, EBISU_LOG_ERROR, "the setup refused the connection to %s.", host);
    } else if (c->tls != NULL && *out_error == EBISU_SOCK_ERROR_TLS) {
        ebisu_z_log(c->logger, EBISU_LOG_ERROR, "TLS handshake failed with %s:%u: errno=%ld",
                host, (unsigned int)port, *out_detail);
    } else {
        ebisu_z_log(c->logger, EBISU_LOG_ERROR, "failed to connect to %s:%u: errno=%ld", host,
                (unsigned int)port, *out_detail);
    }
    return -1;
}

static ebisu_sock_code_t fail_with(ebisu_zephyr_tcp_socket_t* sock, ebisu_sock_error_t error,
        long detail)
{
    sock->_error = error;
    sock->_error_detail = detail;
    return EBISU_SOCK_FAIL;
}

/* What the socket connects with: its own, and the TLS configuration's. */
static void connect_of(const ebisu_zephyr_tcp_socket_t* sock, const ebisu_zephyr_tls_t* tls,
        ebisu_z_connect_t* out)
{
    memset(out, 0, sizeof(*out));
    out->tls = tls;
    out->to_recv = sock->_to_recv;
    out->to_send = sock->_to_send;
    out->to_connect = sock->_to_connect;
    out->keepalive_idle = sock->_keepalive_idle;
    out->keepalive_interval = sock->_keepalive_interval;
    out->keepalive_count = sock->_keepalive_count;
    out->nodelay = sock->_nodelay;
    out->logger = sock->_logger;
    out->setup = sock->_setup;
    out->setup_userdata = sock->_setup_userdata;
}

static ebisu_sock_code_t connect_with(ebisu_zephyr_tcp_socket_t* sock,
        const ebisu_zephyr_tls_t* tls, const char* host, uint16_t port)
{
    ebisu_z_connect_t c;
    sock->_error = EBISU_SOCK_ERROR_NONE;
    sock->_error_detail = 0;
    sock->_recv_timed_out = false;
    sock->_ended = false;
    connect_of(sock, tls, &c);
    sock->_socket = ebisu_z_connect(&c, host, port, &sock->_error, &sock->_error_detail);
    return sock->_socket >= 0 ? EBISU_SOCK_OK : EBISU_SOCK_FAIL;
}

static ebisu_sock_code_t send_on(ebisu_zephyr_tcp_socket_t* sock, const char* buffer,
        size_t length, size_t* out_sent_length)
{
    ssize_t sent;
    *out_sent_length = 0;
    sent = zsock_send(sock->_socket, buffer, length, 0);
    if (sent >= 0) {
        *out_sent_length = (size_t)sent;
        return EBISU_SOCK_OK;
    }
    int err = errno;
    ebisu_z_log(sock->_logger, EBISU_LOG_ERROR, "failed to send: errno=%d", err);
    return fail_with(sock, ebisu_z_io_error(err), err);
}

static ebisu_sock_code_t recv_on(ebisu_zephyr_tcp_socket_t* sock, char* buffer,
        size_t length_to_read, size_t* out_actual_length)
{
    ssize_t received;
    *out_actual_length = 0;
    sock->_recv_timed_out = false;
    if (length_to_read == 0 || sock->_ended) {
        return EBISU_SOCK_OK;
    }
    received = zsock_recv(sock->_socket, buffer, length_to_read, 0);
    if (received >= 0) {
        /* 0 is the end of the stream. */
        if (received == 0) {
            sock->_ended = true;
        }
        *out_actual_length = (size_t)received;
        return EBISU_SOCK_OK;
    }
    int err = errno;
    if (err == EAGAIN || err == EWOULDBLOCK) {
        /* The receive timeout: routine on an idle connection, which goes on
           as it was. Not logged. */
        sock->_recv_timed_out = true;
        return fail_with(sock, EBISU_SOCK_ERROR_TIMEOUT, 0);
    }
    ebisu_z_log(sock->_logger, EBISU_LOG_ERROR, "failed to receive: errno=%d", err);
    return fail_with(sock, ebisu_z_io_error(err), err);
}

static void close_on(ebisu_zephyr_tcp_socket_t* sock)
{
    if (sock->_socket >= 0) {
        (void)zsock_close(sock->_socket);
        sock->_socket = -1;
    }
}

/* Data, the end of the stream and a failure all make the socket readable, and
   recv then returns without waiting. A failure to wait is for recv to
   report. Over TLS, Zephyr's poll counts what it has decrypted. */
static bool recv_wait_on(ebisu_zephyr_tcp_socket_t* sock, uint32_t timeout_ms)
{
    if (sock->_ended) {
        return true;
    }
    return ebisu_z_wait(sock->_socket, false, (int64_t)timeout_ms) != 0;
}

static ebisu_sock_code_t tcp_connect(ebisu_socket_t* self, const char* host, uint16_t port)
{
    ebisu_zephyr_tcp_socket_t* sock = EBISU_CONTAINER_OF(self, ebisu_zephyr_tcp_socket_t, base);
    return connect_with(sock, NULL, host, port);
}

static ebisu_sock_code_t tcp_send(ebisu_socket_t* self, const char* buffer, size_t length,
        size_t* out_sent_length)
{
    return send_on(EBISU_CONTAINER_OF(self, ebisu_zephyr_tcp_socket_t, base), buffer, length,
            out_sent_length);
}

static ebisu_sock_code_t tcp_recv(ebisu_socket_t* self, char* buffer, size_t length_to_read,
        size_t* out_actual_length)
{
    return recv_on(EBISU_CONTAINER_OF(self, ebisu_zephyr_tcp_socket_t, base), buffer,
            length_to_read, out_actual_length);
}

static ebisu_sock_code_t tcp_close(ebisu_socket_t* self)
{
    close_on(EBISU_CONTAINER_OF(self, ebisu_zephyr_tcp_socket_t, base));
    return EBISU_SOCK_OK;
}

static bool tcp_recv_timed_out(ebisu_socket_t* self)
{
    return EBISU_CONTAINER_OF(self, ebisu_zephyr_tcp_socket_t, base)->_recv_timed_out;
}

static ebisu_sock_error_t tcp_last_error(ebisu_socket_t* self, long* out_detail)
{
    ebisu_zephyr_tcp_socket_t* sock = EBISU_CONTAINER_OF(self, ebisu_zephyr_tcp_socket_t, base);
    *out_detail = sock->_error_detail;
    return sock->_error;
}

static bool tcp_recv_wait(ebisu_socket_t* self, uint32_t timeout_ms)
{
    return recv_wait_on(EBISU_CONTAINER_OF(self, ebisu_zephyr_tcp_socket_t, base), timeout_ms);
}

static const ebisu_socket_ops_t tcp_ops = {
    tcp_connect,
    tcp_send,
    tcp_recv,
    tcp_close,
    tcp_recv_timed_out,
    tcp_last_error,
    tcp_recv_wait
};

void ebisu_zephyr_tcp_socket_init(ebisu_zephyr_tcp_socket_t* sock, unsigned int to_recv,
        unsigned int to_send)
{
    memset(sock, 0, sizeof(*sock));
    sock->base.ops = &tcp_ops;
    sock->_socket = -1;
    sock->_to_recv = to_recv;
    sock->_to_send = to_send;
    sock->_to_connect = to_send;
}

void ebisu_zephyr_tcp_socket_set_connect_timeout(ebisu_zephyr_tcp_socket_t* sock,
        unsigned int seconds)
{
    sock->_to_connect = seconds;
}

void ebisu_zephyr_tcp_socket_set_logger(ebisu_zephyr_tcp_socket_t* sock,
        ebisu_logger_t* logger)
{
    sock->_logger = logger;
}

void ebisu_zephyr_tcp_socket_set_keepalive(ebisu_zephyr_tcp_socket_t* sock,
        unsigned int idle_s, unsigned int interval_s, unsigned int count)
{
    sock->_keepalive_idle = idle_s;
    sock->_keepalive_interval = interval_s;
    sock->_keepalive_count = count;
}

void ebisu_zephyr_tcp_socket_set_nodelay(ebisu_zephyr_tcp_socket_t* sock, bool nodelay)
{
    sock->_nodelay = nodelay;
}

void ebisu_zephyr_tcp_socket_set_setup(ebisu_zephyr_tcp_socket_t* sock,
        ebisu_socket_setup_t setup, void* userdata)
{
    sock->_setup = setup;
    sock->_setup_userdata = userdata;
}

bool ebisu_zephyr_tcp_socket_init_options(ebisu_zephyr_tcp_socket_t* sock,
        const ebisu_socket_options_t* options)
{
    ebisu_zephyr_tcp_socket_init(sock, options->to_recv, options->to_send);
    if (options->to_connect > 0) {
        sock->_to_connect = options->to_connect;
    }
    sock->_logger = options->logger;
    sock->_keepalive_idle = options->keepalive_idle;
    sock->_keepalive_interval = options->keepalive_interval;
    sock->_keepalive_count = options->keepalive_count;
    sock->_nodelay = options->nodelay;
    sock->_setup = options->setup;
    sock->_setup_userdata = options->setup_userdata;
#if defined(CONFIG_NET_NATIVE_TCP) && !defined(CONFIG_NET_TCP_KEEPALIVE)
    if (options->keepalive_idle > 0) {
        ebisu_z_log(options->logger, EBISU_LOG_ERROR,
                "the port can't take the option %s.", "keepalive_idle");
        return false;
    }
#endif
    return true;
}

/* The TLS socket: the TCP socket's code, over a TLS socket of Zephyr's. */

static ebisu_sock_code_t tls_connect(ebisu_socket_t* self, const char* host, uint16_t port)
{
    ebisu_zephyr_tls_socket_t* sock = EBISU_CONTAINER_OF(self, ebisu_zephyr_tls_socket_t, base);
    sock->_cipher[0] = '\0';
    return connect_with(&sock->_tcp, sock->_tls, host, port);
}

static ebisu_sock_code_t tls_send(ebisu_socket_t* self, const char* buffer, size_t length,
        size_t* out_sent_length)
{
    return send_on(&EBISU_CONTAINER_OF(self, ebisu_zephyr_tls_socket_t, base)->_tcp, buffer,
            length, out_sent_length);
}

static ebisu_sock_code_t tls_recv(ebisu_socket_t* self, char* buffer, size_t length_to_read,
        size_t* out_actual_length)
{
    return recv_on(&EBISU_CONTAINER_OF(self, ebisu_zephyr_tls_socket_t, base)->_tcp, buffer,
            length_to_read, out_actual_length);
}

static ebisu_sock_code_t tls_close(ebisu_socket_t* self)
{
    close_on(&EBISU_CONTAINER_OF(self, ebisu_zephyr_tls_socket_t, base)->_tcp);
    return EBISU_SOCK_OK;
}

static bool tls_recv_timed_out(ebisu_socket_t* self)
{
    return EBISU_CONTAINER_OF(self, ebisu_zephyr_tls_socket_t, base)->_tcp._recv_timed_out;
}

static ebisu_sock_error_t tls_last_error(ebisu_socket_t* self, long* out_detail)
{
    ebisu_zephyr_tls_socket_t* sock = EBISU_CONTAINER_OF(self, ebisu_zephyr_tls_socket_t, base);
    *out_detail = sock->_tcp._error_detail;
    return sock->_tcp._error;
}

static bool tls_recv_wait(ebisu_socket_t* self, uint32_t timeout_ms)
{
    return recv_wait_on(&EBISU_CONTAINER_OF(self, ebisu_zephyr_tls_socket_t, base)->_tcp,
            timeout_ms);
}

static const ebisu_socket_ops_t tls_ops = {
    tls_connect,
    tls_send,
    tls_recv,
    tls_close,
    tls_recv_timed_out,
    tls_last_error,
    tls_recv_wait
};

void ebisu_zephyr_tls_socket_init(ebisu_zephyr_tls_socket_t* sock,
        const ebisu_zephyr_tls_t* tls, unsigned int to_recv, unsigned int to_send)
{
    memset(sock, 0, sizeof(*sock));
    ebisu_zephyr_tcp_socket_init(&sock->_tcp, to_recv, to_send);
    sock->base.ops = &tls_ops;
    sock->_tls = tls;
}

bool ebisu_zephyr_tls_socket_init_options(ebisu_zephyr_tls_socket_t* sock,
        const ebisu_zephyr_tls_t* tls, const ebisu_socket_options_t* options)
{
    memset(sock, 0, sizeof(*sock));
    sock->base.ops = &tls_ops;
    sock->_tls = tls;
    return ebisu_zephyr_tcp_socket_init_options(&sock->_tcp, options);
}

void ebisu_zephyr_tls_socket_set_logger(ebisu_zephyr_tls_socket_t* sock,
        ebisu_logger_t* logger)
{
    sock->_tcp._logger = logger;
}

const char* ebisu_zephyr_tls_socket_get_protocol(const ebisu_zephyr_tls_socket_t* sock)
{
    return sock->_tcp._socket >= 0 ? "TLS" : NULL;
}

const char* ebisu_zephyr_tls_socket_get_cipher(const ebisu_zephyr_tls_socket_t* sock)
{
    int suite = 0;
    ebisu_z_socklen_t length = sizeof(suite);
    if (sock->_tcp._socket < 0) {
        return NULL;
    }
    if (sock->_cipher[0] == '\0') {
        /* Asked once a connection, and kept for it. */
        ebisu_zephyr_tls_socket_t* kept = (ebisu_zephyr_tls_socket_t*)sock;
        if (zsock_getsockopt(sock->_tcp._socket, EBISU_Z_SOL_TLS, EBISU_Z_TLS_CIPHERSUITE_USED,
                    &suite, &length) != 0) {
            return NULL;
        }
        snprintf(kept->_cipher, sizeof(kept->_cipher), "0x%04X", (unsigned int)suite);
    }
    return sock->_cipher;
}

/* vim:set ts=4 sts=4 sw=4 et fenc=UTF-8 ff=unix: */
