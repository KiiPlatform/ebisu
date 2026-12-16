/* An HTTP client over Zephyr's, http_client_req(). */

#include "ebisu_zephyr_http.h"
#include "ebisu_zephyr_impl.h"

#include <ebisu_object.h>

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/net/http/client.h>
#include <zephyr/net/http/parser.h>
#include <zephyr/net/socket.h>
#include <zephyr/version.h>

/* From 4.2 on, the response's callback returns whether the request goes on. */
#if defined(ZEPHYR_VERSION_CODE) && ZEPHYR_VERSION_CODE >= ZEPHYR_VERSION(4, 2, 0)
#define RESPONSE_CB_STOPS 1
#else
#define RESPONSE_CB_STOPS 0
#endif

/* What a call to perform is at. */
typedef struct perform_t {
    ebisu_zephyr_http_t* http;
    const ebisu_http_request_t* request;
    const ebisu_http_handler_t* handler;
    ebisu_http_response_t* response;
    /* k_uptime_get()'s at which the request's timeout ends, or 0 for none. */
    int64_t deadline;
    /* What a callback ended the request with, or EBISU_HTTP_OK. */
    ebisu_http_code_t stopped;
    /* The response begun: whether on_response was called for it, its
       status, and the header being put together. */
    bool begun;
    bool started;
    uint16_t status;
    bool in_value;
    bool overflow;
    size_t header_length;
    bool complete;
    bool keep_alive;
    /* Whether the server sent more after the response, which nothing asked
       for. */
    bool extra;
    /* Whether read_body was asked, and whether the request went whole. */
    bool body_asked;
    bool sent;
    /* Why sending in a callback failed, an errno, or 0. */
    int send_error;
} perform_t;

static perform_t* perform_of(struct http_parser* parser)
{
    struct http_request* req = CONTAINER_OF(parser, struct http_request, internal.parser);
    return (perform_t*)req->internal.user_data;
}

static void stop(perform_t* p, ebisu_http_code_t code)
{
    if (p->stopped == EBISU_HTTP_OK) {
        p->stopped = code;
    }
}

/* on_response, once a response's status is known: at its first header, or
   at the end of its head. */
static void start_response(perform_t* p, struct http_parser* parser)
{
    if (p->started) {
        return;
    }
    p->started = true;
    p->status = (uint16_t)parser->status_code;
    if (p->status >= 200) {
        p->response->status = p->status;
    }
    if (p->stopped == EBISU_HTTP_OK && !p->handler->on_response(p->status,
                p->handler->userdata)) {
        stop(p, EBISU_HTTP_ERR_HEADER_CALLBACK);
    }
}

/* The header put together, to on_header, or skipped. */
static void end_header(perform_t* p)
{
    if (p->overflow) {
        if (p->status >= 200) {
            p->response->header_skipped = true;
        }
    } else if (p->stopped == EBISU_HTTP_OK && !p->handler->on_header(p->http->_header,
                p->header_length, p->handler->userdata)) {
        stop(p, EBISU_HTTP_ERR_HEADER_CALLBACK);
    }
    p->header_length = 0;
    p->overflow = false;
    p->in_value = false;
}

static void add_to_header(perform_t* p, const char* at, size_t length)
{
    if (p->overflow) {
        return;
    }
    if (length > p->http->_header_size - p->header_length) {
        p->overflow = true;
        return;
    }
    memcpy(p->http->_header + p->header_length, at, length);
    p->header_length += length;
}

static int on_message_begin(struct http_parser* parser)
{
    perform_t* p = perform_of(parser);
    if (p->complete) {
        p->extra = true;
        return 0;
    }
    p->begun = true;
    p->started = false;
    p->in_value = false;
    p->overflow = false;
    p->header_length = 0;
    return 0;
}

/* http_parser gives a header's name, and its value, in as many parts as the
   buffer cut it into: a name's part after a value's starts the next. */
static int on_header_field(struct http_parser* parser, const char* at, size_t length)
{
    perform_t* p = perform_of(parser);
    if (p->complete) {
        return 0;
    }
    start_response(p, parser);
    if (p->in_value) {
        end_header(p);
    }
    add_to_header(p, at, length);
    return 0;
}

/* Called for an empty value too, with a length of 0. */
static int on_header_value(struct http_parser* parser, const char* at, size_t length)
{
    perform_t* p = perform_of(parser);
    if (p->complete) {
        return 0;
    }
    if (!p->in_value) {
        add_to_header(p, ": ", 2);
        p->in_value = true;
    }
    add_to_header(p, at, length);
    return 0;
}

static int on_headers_complete(struct http_parser* parser)
{
    perform_t* p = perform_of(parser);
    if (p->complete) {
        return 0;
    }
    start_response(p, parser);
    if (p->in_value || p->header_length > 0 || p->overflow) {
        end_header(p);
    }
    return 0;
}

static int on_body(struct http_parser* parser, const char* at, size_t length)
{
    perform_t* p = perform_of(parser);
    if (length > 0 && !p->complete && p->stopped == EBISU_HTTP_OK &&
            !p->handler->on_body(at, length,
                p->handler->userdata)) {
        stop(p, EBISU_HTTP_ERR_BODY_CALLBACK);
    }
    return 0;
}

static int on_message_complete(struct http_parser* parser)
{
    perform_t* p = perform_of(parser);
    if (p->complete) {
        return 0;
    }
    p->complete = true;
    p->keep_alive = http_should_keep_alive(parser) != 0;
    return 0;
}

static const struct http_parser_settings parser_settings = {
    .on_message_begin = on_message_begin,
    .on_header_field = on_header_field,
    .on_header_value = on_header_value,
    .on_headers_complete = on_headers_complete,
    .on_body = on_body,
    .on_message_complete = on_message_complete,
};

/* Zephyr's client calls it with what it read: the parser's callbacks have
   handed it over already. From 4.2 on, it stops the request once a callback
   has. */
#if RESPONSE_CB_STOPS
static int on_response(struct http_response* rsp, enum http_final_call final, void* user_data)
{
    perform_t* p = (perform_t*)user_data;
    (void)rsp;
    (void)final;
    return p->stopped != EBISU_HTTP_OK ? -1 : 0;
}
#else
static void on_response(struct http_response* rsp, enum http_final_call final, void* user_data)
{
    (void)rsp;
    (void)final;
    (void)user_data;
}
#endif

/* Sends it all before the deadline. The bytes sent, or -1 with send_error. */
static int send_all(perform_t* p, int s, const char* data, size_t length)
{
    size_t sent = 0;
    while (sent < length) {
        int64_t left = -1;
        ssize_t ret;
        if (p->deadline != 0) {
            left = p->deadline - k_uptime_get();
            if (left <= 0) {
                p->send_error = ETIMEDOUT;
                return -1;
            }
        }
        if (ebisu_z_wait(s, true, left) == 0) {
            p->send_error = ETIMEDOUT;
            return -1;
        }
        ret = zsock_send(s, data + sent, length - sent, ZSOCK_MSG_DONTWAIT);
        if (ret < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                continue;
            }
            p->send_error = errno;
            return -1;
        }
        sent += (size_t)ret;
    }
    return (int)sent;
}

/* Whether the method may have a body, as khc takes it. */
static bool can_have_body(const char* method)
{
    return strcmp(method, "GET") != 0 && strcmp(method, "HEAD") != 0 &&
        strcmp(method, "DELETE") != 0;
}

/* After Host: the request's headers, and how the body is framed. Zephyr's
   client ends the head after this. */
static int send_headers(int sock, struct http_request* req, void* user_data)
{
    perform_t* p = (perform_t*)user_data;
    const ebisu_http_request_t* request = p->request;
    char framing[48];
    int total = 0;
    int ret;
    (void)req;
    if (request->headers != NULL && request->headers_length > 0) {
        ret = send_all(p, sock, request->headers, request->headers_length);
        if (ret < 0) {
            return -1;
        }
        total += ret;
    }
    framing[0] = '\0';
    if (p->handler->read_body != NULL && request->body_length == EBISU_HTTP_BODY_LENGTH_UNKNOWN) {
        strcpy(framing, "Transfer-Encoding: chunked\r\n");
    } else if (p->handler->read_body != NULL) {
        snprintf(framing, sizeof(framing), "Content-Length: %zu\r\n", request->body_length);
    } else if (can_have_body(request->method)) {
        strcpy(framing, "Content-Length: 0\r\n");
    }
    if (framing[0] != '\0') {
        ret = send_all(p, sock, framing, strlen(framing));
        if (ret < 0) {
            return -1;
        }
        total += ret;
    }
    if (p->handler->read_body == NULL) {
        p->sent = true;
    }
    return total;
}

/* The body, from read_body, in the client's buffer: whole, or in chunks. */
static int send_body(int sock, struct http_request* req, void* user_data)
{
    perform_t* p = (perform_t*)user_data;
    ebisu_zephyr_http_t* http = p->http;
    bool chunked = p->request->body_length == EBISU_HTTP_BODY_LENGTH_UNKNOWN;
    size_t left = p->request->body_length;
    /* Room for a chunk's size line before it, and its CRLF after. */
    size_t room = chunked ? http->_buffer_size - 12 : http->_buffer_size;
    char* into = chunked ? http->_buffer + 10 : http->_buffer;
    int total = 0;
    (void)req;
    p->body_asked = true;
    if (chunked && http->_buffer_size <= 12) {
        stop(p, EBISU_HTTP_ERR_TOO_LARGE_DATA);
        return -1;
    }
    for (;;) {
        size_t ask = chunked || left > room ? room : left;
        size_t got = 0;
        int ret;
        if (!chunked && left == 0) {
            break;
        }
        if (!p->handler->read_body(into, ask, &got, p->handler->userdata) || got > ask ||
                (!chunked && got == 0)) {
            stop(p, EBISU_HTTP_ERR_READ_CALLBACK);
            return -1;
        }
        if (chunked) {
            /* The size in hex, right before the data, and CRLF after it. */
            char line[12];
            int line_length = snprintf(line, sizeof(line), "%zx\r\n", got);
            memcpy(into - line_length, line, (size_t)line_length);
            memcpy(into + got, "\r\n", 2);
            ret = send_all(p, sock, into - line_length, (size_t)line_length + got + 2);
            if (ret < 0) {
                return -1;
            }
            total += ret;
            if (got == 0) {
                break;
            }
        } else {
            ret = send_all(p, sock, into, got);
            if (ret < 0) {
                return -1;
            }
            total += ret;
            left -= got;
        }
    }
    p->sent = true;
    return total;
}

static bool to_method(const char* method, enum http_method* out)
{
    static const struct {
        const char* name;
        enum http_method method;
    } methods[] = {
        { "GET", HTTP_GET }, { "POST", HTTP_POST }, { "PUT", HTTP_PUT },
        { "PATCH", HTTP_PATCH }, { "DELETE", HTTP_DELETE }, { "HEAD", HTTP_HEAD },
        { "OPTIONS", HTTP_OPTIONS },
    };
    for (size_t i = 0; i < ARRAY_SIZE(methods); ++i) {
        if (strcmp(method, methods[i].name) == 0) {
            *out = methods[i].method;
            return true;
        }
    }
    return false;
}

/* Whether a field of the request is one HTTP can carry in its place: no
   space or control character. */
static bool is_token(const char* s)
{
    if (s == NULL || *s == '\0') {
        return false;
    }
    for (; *s != '\0'; ++s) {
        if ((unsigned char)*s <= ' ' || *s == 0x7f) {
            return false;
        }
    }
    return true;
}

void ebisu_zephyr_http_close(ebisu_zephyr_http_t* http)
{
    if (http->_socket >= 0) {
        (void)zsock_close(http->_socket);
        http->_socket = -1;
    }
}

/* Whether the connection kept is to where the request goes, and the server
   hasn't closed it, nor sent anything since: what is readable on an idle
   connection is its end, or something no request asked for. */
static bool kept_for(ebisu_zephyr_http_t* http, const ebisu_http_request_t* request,
        uint16_t port)
{
    if (http->_socket < 0) {
        return false;
    }
    if (http->_port != port || http->_socket_tls != request->tls ||
            strcmp(http->_host, request->host) != 0 ||
            ebisu_z_wait(http->_socket, false, 0) != 0) {
        ebisu_zephyr_http_close(http);
        return false;
    }
    return true;
}

static ebisu_http_code_t connect_for(ebisu_zephyr_http_t* http,
        const ebisu_http_request_t* request, uint16_t port, int64_t deadline,
        ebisu_http_response_t* response)
{
    ebisu_z_connect_t c;
    memset(&c, 0, sizeof(c));
    c.tls = request->tls ? http->_tls : NULL;
    c.to_connect = http->_to_connect;
    c.logger = http->_logger;
    c.deadline = deadline;
    http->_socket = ebisu_z_connect(&c, request->host, port, &response->sock_error,
            &response->sock_error_detail);
    if (http->_socket < 0) {
        return response->sock_error == EBISU_SOCK_ERROR_TIMEOUT ?
            EBISU_HTTP_ERR_TIMEOUT : EBISU_HTTP_ERR_CONNECT;
    }
    if (strlen(request->host) < sizeof(http->_host)) {
        strcpy(http->_host, request->host);
        http->_port = port;
        http->_socket_tls = request->tls;
    } else {
        /* Too long to keep: used for this request only. */
        http->_host[0] = '\0';
    }
    return EBISU_HTTP_OK;
}

/* What http_client_req()'s failure is, after what the callbacks saw. */
static ebisu_http_code_t failure(perform_t* p, int ret)
{
    ebisu_http_response_t* response = p->response;
    if (p->stopped != EBISU_HTTP_OK) {
        return p->stopped;
    }
    if (ret == -ETIMEDOUT || p->send_error == ETIMEDOUT) {
        return EBISU_HTTP_ERR_TIMEOUT;
    }
    if (ret == -EBADMSG || ret == -EINVAL) {
        return EBISU_HTTP_ERR_INVALID_RESPONSE;
    }
    if (ret == -ENOMEM) {
        return EBISU_HTTP_ERR_TOO_LARGE_DATA;
    }
    response->sock_error = ebisu_z_io_error(p->send_error != 0 ? p->send_error : -ret);
    response->sock_error_detail = p->send_error != 0 ? p->send_error : -ret;
    return p->begun || p->sent ? EBISU_HTTP_ERR_RECV : EBISU_HTTP_ERR_SEND;
}

static ebisu_http_code_t perform_once(ebisu_zephyr_http_t* http, perform_t* p,
        enum http_method method, char* port_text, bool* out_retry)
{
    const ebisu_http_request_t* request = p->request;
    struct http_request* req = &http->_request;
    uint16_t port = request->port != 0 ? request->port : (request->tls ? 443 : 80);
    bool reused = kept_for(http, request, port);
    /* No limit: the longest http_client_req() takes, 24 days, as it takes
       SYS_FOREVER_MS for none only from Zephyr 4.0 on, and before, as a time
       already past. */
    int32_t timeout = INT32_MAX;
    int ret;
    *out_retry = false;
    if (!reused) {
        ebisu_http_code_t code = connect_for(http, request, port, p->deadline, p->response);
        if (code != EBISU_HTTP_OK) {
            return code;
        }
    }
    if (p->deadline != 0) {
        int64_t left = p->deadline - k_uptime_get();
        if (left <= 0) {
            ebisu_zephyr_http_close(http);
            return EBISU_HTTP_ERR_TIMEOUT;
        }
        timeout = left > INT32_MAX ? INT32_MAX : (int32_t)left;
    }
    memset(req, 0, sizeof(*req));
    req->method = method;
    req->url = request->path;
    req->protocol = "HTTP/1.1";
    req->host = request->host;
    req->port = request->port != 0 ? port_text : NULL;
    req->http_cb = &parser_settings;
    req->response = on_response;
    req->recv_buf = (uint8_t*)http->_buffer;
    req->recv_buf_len = http->_buffer_size;
    req->optional_headers_cb = send_headers;
    req->payload_cb = p->handler->read_body != NULL ? send_body : NULL;
    ret = http_client_req(http->_socket, req, timeout, p);
    if (ret >= 0 && p->stopped == EBISU_HTTP_OK && !p->begun) {
        /* Zephyr's null response: the server closed the connection without a
           word, as one closes a connection it kept once it has had enough of
           it. Again on a new connection, if the body wasn't asked for. */
        ebisu_zephyr_http_close(http);
        if (reused && !p->body_asked) {
            *out_retry = true;
        }
        p->response->sock_error = EBISU_SOCK_ERROR_CLOSED;
        return EBISU_HTTP_ERR_RECV;
    }
    if (ret < 0) {
        ebisu_http_code_t code = failure(p, ret);
        ebisu_zephyr_http_close(http);
        if (reused && !p->begun && !p->body_asked && p->stopped == EBISU_HTTP_OK &&
                (ret == -ECONNRESET || ret == -EPIPE || ret == -ENOTCONN)) {
            *out_retry = true;
        } else if (p->stopped == EBISU_HTTP_OK) {
            ebisu_z_log(http->_logger, EBISU_LOG_ERROR, "request to %s failed: %d", request->host,
                    ret);
        }
        return code;
    }
    if (p->stopped != EBISU_HTTP_OK) {
        /* Before 4.2, the rest of the response was read and dropped. */
        ebisu_zephyr_http_close(http);
        return p->stopped;
    }
    if (p->status < 200) {
        /* An interim response, which Zephyr's client took for the whole. */
        ebisu_zephyr_http_close(http);
        return EBISU_HTTP_ERR_INVALID_RESPONSE;
    }
    /* What the server sent after the response, which nothing asked for, ends
       the connection too. */
    if (!p->keep_alive || p->extra || http->_host[0] == '\0') {
        ebisu_zephyr_http_close(http);
    }
    return EBISU_HTTP_OK;
}

static ebisu_http_code_t perform(ebisu_http_t* self, const ebisu_http_request_t* request,
        const ebisu_http_handler_t* handler, ebisu_http_response_t* out_response)
{
    ebisu_zephyr_http_t* http = EBISU_CONTAINER_OF(self, ebisu_zephyr_http_t, base);
    enum http_method method;
    char port_text[6];
    perform_t p;
    bool retry = false;
    ebisu_http_code_t code;
    memset(out_response, 0, sizeof(*out_response));
    if (!to_method(request->method, &method) || !is_token(request->host) ||
            !is_token(request->path) || (request->tls && http->_tls == NULL)) {
        return EBISU_HTTP_ERR_FAIL;
    }
    snprintf(port_text, sizeof(port_text), "%u", (unsigned int)request->port);
    memset(&p, 0, sizeof(p));
    p.http = http;
    p.request = request;
    p.handler = handler;
    p.response = out_response;
    p.deadline = request->timeout_ms != 0 ? k_uptime_get() + request->timeout_ms : 0;
    code = perform_once(http, &p, method, port_text, &retry);
    if (retry) {
        int64_t deadline = p.deadline;
        memset(out_response, 0, sizeof(*out_response));
        memset(&p, 0, sizeof(p));
        p.http = http;
        p.request = request;
        p.handler = handler;
        p.response = out_response;
        p.deadline = deadline;
        code = perform_once(http, &p, method, port_text, &retry);
    }
    return code;
}

static const ebisu_http_ops_t http_ops = { perform };

void ebisu_zephyr_http_init(ebisu_zephyr_http_t* http, const ebisu_zephyr_tls_t* tls,
        char* buffer, size_t buffer_size, char* header, size_t header_size)
{
    memset(http, 0, sizeof(*http));
    http->base.ops = &http_ops;
    http->_tls = tls;
    http->_buffer = buffer;
    http->_buffer_size = buffer_size;
    http->_header = header;
    http->_header_size = header_size;
    http->_socket = -1;
}

void ebisu_zephyr_http_set_connect_timeout(ebisu_zephyr_http_t* http, unsigned int seconds)
{
    http->_to_connect = seconds;
}

void ebisu_zephyr_http_set_logger(ebisu_zephyr_http_t* http, ebisu_logger_t* logger)
{
    http->_logger = logger;
}

/* vim:set ts=4 sts=4 sw=4 et fenc=UTF-8 ff=unix: */
