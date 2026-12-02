#include "ebisu_posix.h"

#include <sys/socket.h>
#include <sys/time.h>
#include <errno.h>
#include <limits.h>
#include <poll.h>
#include <string.h>
#include <unistd.h>

#ifdef EBISU_NO_LOG
/* Built without logging, a diagnostic is left out, its message too, and its
   arguments aren't evaluated. */
#define log_to(logger, level, ...) ((void)0)
#else
/* Sends a diagnostic to logger. Without one, it goes nowhere. */
#define log_to(logger, level, ...) ebisu_log((logger), (level), __VA_ARGS__)
#endif

/* Looking the host up and connecting, with log_to() defined above. */
#include "ebisu_posix_connect.h"

static ebisu_sock_code_t tcp_connect(ebisu_socket_t* self, const char* host, uint16_t port);
static ebisu_sock_code_t tcp_send(ebisu_socket_t* self, const char* buffer, size_t length,
        size_t* out_sent_length);
static ebisu_sock_code_t tcp_recv(ebisu_socket_t* self, char* buffer, size_t length_to_read,
        size_t* out_actual_length);
static ebisu_sock_code_t tcp_close(ebisu_socket_t* self);
static bool tcp_recv_timed_out(ebisu_socket_t* self);
static ebisu_sock_error_t tcp_last_error(ebisu_socket_t* self, long* out_detail);
static bool tcp_recv_wait(ebisu_socket_t* self, uint32_t timeout_ms);

static const ebisu_socket_ops_t tcp_ops = {
    tcp_connect,
    tcp_send,
    tcp_recv,
    tcp_close,
    tcp_recv_timed_out,
    tcp_last_error,
    tcp_recv_wait
};

void ebisu_posix_tcp_socket_init(
        ebisu_posix_tcp_socket_t* sock,
        unsigned int to_recv,
        unsigned int to_send)
{
    memset(sock, 0, sizeof(*sock));
    sock->base.ops = &tcp_ops;
    sock->socket = -1;
    sock->to_recv = to_recv;
    sock->to_send = to_send;
    sock->to_connect = to_send;
}

void ebisu_posix_tcp_socket_set_connect_timeout(ebisu_posix_tcp_socket_t* sock,
        unsigned int seconds)
{
    sock->to_connect = seconds;
}

void ebisu_posix_tcp_socket_set_logger(ebisu_posix_tcp_socket_t* sock,
        ebisu_logger_t* logger)
{
    sock->logger = logger;
}

void ebisu_posix_tcp_socket_set_keepalive(ebisu_posix_tcp_socket_t* sock,
        unsigned int idle_s, unsigned int interval_s, unsigned int count)
{
    sock->keepalive_idle = idle_s;
    sock->keepalive_interval = interval_s;
    sock->keepalive_count = count;
}

void ebisu_posix_tcp_socket_set_nodelay(ebisu_posix_tcp_socket_t* sock, bool nodelay)
{
    sock->nodelay = nodelay;
}

void ebisu_posix_tcp_socket_set_setup(ebisu_posix_tcp_socket_t* sock,
        ebisu_socket_setup_t setup, void* userdata)
{
    sock->setup = setup;
    sock->setup_userdata = userdata;
}

bool ebisu_posix_tcp_socket_init_options(ebisu_posix_tcp_socket_t* sock,
        const ebisu_socket_options_t* options)
{
    ebisu_posix_tcp_socket_init(sock, options->to_recv, options->to_send);
    if (options->to_connect > 0) {
        sock->to_connect = options->to_connect;
    }
    sock->logger = options->logger;
    sock->keepalive_idle = options->keepalive_idle;
    sock->keepalive_interval = options->keepalive_interval;
    sock->keepalive_count = options->keepalive_count;
    sock->nodelay = options->nodelay;
    sock->setup = options->setup;
    sock->setup_userdata = options->setup_userdata;
    return takes_keepalive(options);
}

/* Says why an operation failed, for last_error, and returns EBISU_SOCK_FAIL. */
static ebisu_sock_code_t fail_with(ebisu_posix_tcp_socket_t* ctx, ebisu_sock_error_t error,
        long detail)
{
    ctx->error = error;
    ctx->error_detail = detail;
    return EBISU_SOCK_FAIL;
}

/* What errno is, after a send() or recv() on a connection made. */
static ebisu_sock_error_t io_error(int saved_errno)
{
    if (saved_errno == EAGAIN || saved_errno == EWOULDBLOCK) {
        /* The socket's timeout, as these sockets block. */
        return EBISU_SOCK_ERROR_TIMEOUT;
    }
    if (saved_errno == EPIPE || saved_errno == ECONNRESET) {
        return EBISU_SOCK_ERROR_CLOSED;
    }
    return EBISU_SOCK_ERROR_OTHER;
}

static void set_timeout(int sock, int option, unsigned int seconds)
{
    if (seconds > 0) {
        struct timeval tv;
        tv.tv_sec = seconds;
        tv.tv_usec = 0;
        setsockopt(sock, SOL_SOCKET, option, (const char*)&tv, sizeof(tv));
    }
}

static ebisu_sock_code_t tcp_connect(ebisu_socket_t* self, const char* host, uint16_t port)
{
    ebisu_posix_tcp_socket_t* ctx = EBISU_CONTAINER_OF(self, ebisu_posix_tcp_socket_t, base);
    ebisu_sock_error_t error = EBISU_SOCK_ERROR_OTHER;
    long detail = 0;
    int sock = connect_to_host(host, port, ctx->to_connect, ctx->logger, ctx->setup,
            ctx->setup_userdata, &error, &detail, ctx->last_address, &ctx->last_address_size);
    if (sock < 0) {
        return fail_with(ctx, error, detail);
    }
    set_timeout(sock, SO_RCVTIMEO, ctx->to_recv);
    set_timeout(sock, SO_SNDTIMEO, ctx->to_send);
    const tcp_options_t options = {
        ctx->keepalive_idle, ctx->keepalive_interval, ctx->keepalive_count, ctx->nodelay
    };
    set_tcp_options(sock, &options, ctx->logger);
#if !defined(MSG_NOSIGNAL) && defined(SO_NOSIGPIPE)
    /* Where send() can't be asked not to raise SIGPIPE, as on macOS, the
       socket is. */
    int on = 1;
    setsockopt(sock, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof(on));
#endif
    ctx->socket = sock;
    ctx->recv_errno = 0;
    return EBISU_SOCK_OK;
}

/* When a timeout of timeout_s, 0 for none, started now runs out, as
   wait_for() takes it: 0 for never. */
static int64_t deadline_after(unsigned int timeout_s)
{
    return timeout_s > 0 ? monotonic_ms() + (int64_t)timeout_s * 1000 : 0;
}

/* After send() or recv() failed with EINTR: a socket with a timeout set fails
   so on a signal even with SA_RESTART, and the next call would start the
   timeout again, so that signals coming more often than it kept it from
   running out. Waits instead for what is left of it, and whether the socket
   is ready for events by then: false with errno EAGAIN if it isn't, as when
   the timeout runs out in the call. */
static bool ready_after_signal(int sock, short events, int64_t deadline_ms)
{
    int ready = wait_for(sock, events, deadline_ms);
    if (ready == 0) {
        errno = EAGAIN;
    }
    return ready == 1;
}

static ebisu_sock_code_t tcp_send(ebisu_socket_t* self, const char* buffer, size_t length,
        size_t* out_sent_length)
{
    ebisu_posix_tcp_socket_t* ctx = EBISU_CONTAINER_OF(self, ebisu_posix_tcp_socket_t, base);
    *out_sent_length = 0;
    int flags = 0;
#ifdef MSG_NOSIGNAL
    /* A peer that has gone makes send() fail with EPIPE, rather than end the
       program. */
    flags = MSG_NOSIGNAL;
#endif
    const int64_t deadline_ms = deadline_after(ctx->to_send);
    ssize_t sent;
    do {
        sent = send(ctx->socket, buffer, length, flags);
    } while (sent < 0 && errno == EINTR &&
            ready_after_signal(ctx->socket, POLLOUT, deadline_ms));
    if (sent >= 0) {
        *out_sent_length = (size_t)sent;
        return EBISU_SOCK_OK;
    }
    int saved_errno = errno;
    log_to(ctx->logger, EBISU_LOG_ERROR, "failed to send: errno=%d: %s", saved_errno,
            strerror(saved_errno));
    return fail_with(ctx, io_error(saved_errno), saved_errno);
}

static ebisu_sock_code_t tcp_recv(ebisu_socket_t* self, char* buffer, size_t length_to_read,
        size_t* out_actual_length)
{
    ebisu_posix_tcp_socket_t* ctx = EBISU_CONTAINER_OF(self, ebisu_posix_tcp_socket_t, base);
    *out_actual_length = 0;
    const int64_t deadline_ms = deadline_after(ctx->to_recv);
    ssize_t received;
    do {
        received = recv(ctx->socket, buffer, length_to_read, 0);
    } while (received < 0 && errno == EINTR &&
            ready_after_signal(ctx->socket, POLLIN, deadline_ms));
    if (received >= 0) {
        /* 0 is the end of the stream. */
        ctx->recv_errno = 0;
        *out_actual_length = (size_t)received;
        return EBISU_SOCK_OK;
    }
    ctx->recv_errno = errno;
    if (tcp_recv_timed_out(self)) {
        /* The receive timeout. Not EBISU_SOCK_AGAIN, on which khc reads again
           at once, and for good if the server has gone. Not logged: on an
           idle connection it is routine. */
        return fail_with(ctx, EBISU_SOCK_ERROR_TIMEOUT, 0);
    }
    log_to(ctx->logger, EBISU_LOG_ERROR, "failed to receive: errno=%d: %s", ctx->recv_errno,
            strerror(ctx->recv_errno));
    return fail_with(ctx, io_error(ctx->recv_errno), ctx->recv_errno);
}

/* tcp_recv() returns EBISU_SOCK_FAIL both when the receive timeout set with
   SO_RCVTIMEO in tcp_connect() runs out, which makes recv() fail with EAGAIN or
   EWOULDBLOCK, and when the connection fails. */
static bool tcp_recv_timed_out(ebisu_socket_t* self)
{
    ebisu_posix_tcp_socket_t* ctx = EBISU_CONTAINER_OF(self, ebisu_posix_tcp_socket_t, base);
    return ctx->recv_errno == EAGAIN || ctx->recv_errno == EWOULDBLOCK;
}

static ebisu_sock_error_t tcp_last_error(ebisu_socket_t* self, long* out_detail)
{
    ebisu_posix_tcp_socket_t* ctx = EBISU_CONTAINER_OF(self, ebisu_posix_tcp_socket_t, base);
    *out_detail = ctx->error_detail;
    return ctx->error;
}

/* Data, the end of the stream and a failure all make the socket readable, and
   recv() then returns without waiting. A failure of poll() is for tcp_recv()
   to report. A signal has it wait for what is left of the timeout: false,
   before it ran out, had the MQTT task count a whole turn for a wait cut
   short. */
static bool tcp_recv_wait(ebisu_socket_t* self, uint32_t timeout_ms)
{
    ebisu_posix_tcp_socket_t* ctx = EBISU_CONTAINER_OF(self, ebisu_posix_tcp_socket_t, base);
    const int64_t deadline_ms = monotonic_ms() + (int64_t)timeout_ms;
    int64_t left_ms = timeout_ms;
    for (;;) {
        struct pollfd p;
        p.fd = ctx->socket;
        p.events = POLLIN;
        p.revents = 0;
        int ret = poll(&p, 1, left_ms > INT_MAX ? INT_MAX : (int)left_ms);
        if (ret >= 0 || errno != EINTR) {
            return ret != 0;
        }
        left_ms = deadline_ms - monotonic_ms();
        if (left_ms <= 0) {
            return false;
        }
    }
}

static ebisu_sock_code_t tcp_close(ebisu_socket_t* self)
{
    ebisu_posix_tcp_socket_t* ctx = EBISU_CONTAINER_OF(self, ebisu_posix_tcp_socket_t, base);
    if (ctx->socket >= 0) {
        close(ctx->socket);
        ctx->socket = -1;
    }
    return EBISU_SOCK_OK;
}
/* vim:set ts=4 sts=4 sw=4 et fenc=UTF-8 ff=unix: */
