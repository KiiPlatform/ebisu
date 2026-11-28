/**
 * @file ebisu_http.h
 * @brief An HTTP client: what sends a request and reads its response for
 * whatever is written against it.
 *
 * A client is an object, as ebisu_object.h describes, with one operation,
 * perform. Each call carries the whole request and the callbacks that give
 * its body and take the response, so a client keeps nothing of a request
 * between calls, and what is the client's own, such as its socket, its
 * buffers, a proxy or a log, is set on it by the application. kii sends its
 * requests through the client set with kii_set_http().
 */
#ifndef EBISU_HTTP_H
#define EBISU_HTTP_H

#include "ebisu_object.h"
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

/** \brief How a request ended. */
typedef enum ebisu_http_code_t {
    /** \brief The response was read whole, whatever its status. */
    EBISU_HTTP_OK,
    /** \brief Nothing was sent: a field of the request is one HTTP can't
     * carry, such as a path with a space in it, or the client isn't set up to
     * send it. */
    EBISU_HTTP_ERR_FAIL,
    /** \brief No connection was made. ebisu_http_response_t::sock_error says
     * why, if the client can tell. */
    EBISU_HTTP_ERR_CONNECT,
    /** \brief The connection failed while the request was being sent. */
    EBISU_HTTP_ERR_SEND,
    /** \brief The connection failed, or closed, before the response ended. */
    EBISU_HTTP_ERR_RECV,
    /** \brief The request took longer than ebisu_http_request_t::timeout_ms. */
    EBISU_HTTP_ERR_TIMEOUT,
    /** \brief The response isn't one the client can read: its status line
     * isn't one, or it doesn't say where its body ends. */
    EBISU_HTTP_ERR_INVALID_RESPONSE,
    /** \brief A field of the request is longer than the client has room for,
     * or a header it needs to read the response is. */
    EBISU_HTTP_ERR_TOO_LARGE_DATA,
    /** \brief The client couldn't allocate what it needed. */
    EBISU_HTTP_ERR_ALLOCATION,
    /** \brief ebisu_http_handler_t::read_body failed, gave more than it was
     * asked for, or ended a body of known length early. */
    EBISU_HTTP_ERR_READ_CALLBACK,
    /** \brief ebisu_http_handler_t::on_response or on_header returned
     * false. */
    EBISU_HTTP_ERR_HEADER_CALLBACK,
    /** \brief ebisu_http_handler_t::on_body returned false. */
    EBISU_HTTP_ERR_BODY_CALLBACK,
    /** \brief The client's own way of cancelling a request, if it has one,
     * cancelled it. */
    EBISU_HTTP_ERR_CANCELLED
} ebisu_http_code_t;

/** \brief A body whose length is unknown until it ends: it is sent chunked. */
#define EBISU_HTTP_BODY_LENGTH_UNKNOWN ((size_t)-1)

/**
 * \brief A request.
 *
 * What it points to stays as it is until perform returns.
 */
typedef struct ebisu_http_request_t {
    /** \brief The method, such as "GET" or "POST", terminated. */
    const char* method;
    /** \brief The host, terminated, as the client's connection takes it. */
    const char* host;
    /** \brief The path and query, terminated, percent-encoded already: sent
     * as it is. */
    const char* path;
    /** \brief Whether the request goes over TLS, or else in plain HTTP. */
    bool tls;
    /** \brief The port, or 0 for the scheme's own: 443 over TLS, 80 in plain
     * HTTP. A port that isn't the scheme's own goes after the host in the
     * Host header. */
    uint16_t port;
    /** \brief The headers to send, or NULL: lines one after the other, each
     * "Name: value" and its CRLF, as "Accept: text/plain\r\nX-Id: 7\r\n". The
     * client adds those HTTP itself needs, such as Host, and Content-Length or
     * Transfer-Encoding. */
    const char* headers;
    /** \brief How many bytes headers takes, without a terminating NUL. */
    size_t headers_length;
    /** \brief The body's length, given whole by read_body, or
     * EBISU_HTTP_BODY_LENGTH_UNKNOWN to send it chunked. Ignored without a
     * read_body. */
    size_t body_length;
    /** \brief The longest the request may take, from the call to perform to
     * the end of the response, in milliseconds, or 0 for no limit. */
    uint32_t timeout_ms;
} ebisu_http_request_t;

/**
 * \brief What a client calls as it performs a request.
 *
 * Each callback is called from within perform, in the task that called it.
 * A callback that returns false stops the request, which then ends with the
 * code it says, the connection closed.
 */
typedef struct ebisu_http_handler_t {
    /**
     * \brief Gives the next part of the request's body.
     *
     * NULL for a request without a body. A client asks for the body once in
     * each call to perform, from its start to its end: it doesn't send it
     * again within the call, as on a connection it kept that turns out to
     * have closed.
     *
     * \param [out] buffer Where to write it.
     * \param [in] size The most to write.
     * \param [out] out_length How much was written: 0 once the body has
     * ended.
     * \param [in, out] userdata ebisu_http_handler_t::userdata.
     * \return false to fail the request with EBISU_HTTP_ERR_READ_CALLBACK.
     */
    bool (*read_body)(char* buffer, size_t size, size_t* out_length, void* userdata);
    /**
     * \brief A response starts.
     *
     * Once for each response, before its headers: an interim 1xx one first,
     * if the server sends one, and the final one last. Required.
     *
     * \param [in] status Its status code, from 100 to 999.
     * \param [in, out] userdata ebisu_http_handler_t::userdata.
     * \return false to fail the request with EBISU_HTTP_ERR_HEADER_CALLBACK.
     */
    bool (*on_response)(uint16_t status, void* userdata);
    /**
     * \brief A header of the response that started last.
     *
     * Each as it came, "Name: value" without its CRLF, its name's case as the
     * server wrote it. Required.
     *
     * \param [in] field The header, not terminated.
     * \param [in] length Its length.
     * \param [in, out] userdata ebisu_http_handler_t::userdata.
     * \return false to fail the request with EBISU_HTTP_ERR_HEADER_CALLBACK.
     */
    bool (*on_header)(const char* field, size_t length, void* userdata);
    /**
     * \brief The next part of the final response's body.
     *
     * Not called for a response without a body. Required.
     *
     * \param [in] data The part, without any of the transfer's framing.
     * \param [in] length Its length, more than 0.
     * \param [in, out] userdata ebisu_http_handler_t::userdata.
     * \return false to fail the request with EBISU_HTTP_ERR_BODY_CALLBACK.
     */
    bool (*on_body)(const char* data, size_t length, void* userdata);
    /** \brief Given to each of the callbacks. */
    void* userdata;
} ebisu_http_handler_t;

/** \brief What a client says of the request it performed, whatever perform
 * returned. */
typedef struct ebisu_http_response_t {
    /** \brief The final response's status code, or 0 if none came. */
    uint16_t status;
    /** \brief Whether a header of the final response didn't reach on_header,
     * being longer than the client has room for: what it said isn't known,
     * where the response otherwise seems not to have said it. */
    bool header_skipped;
    /** \brief After EBISU_HTTP_ERR_CONNECT, EBISU_HTTP_ERR_SEND or
     * EBISU_HTTP_ERR_RECV, why, as ebisu_socket_ops_t::last_error tells it,
     * or EBISU_SOCK_ERROR_NONE if the client can't tell or nothing failed. */
    ebisu_sock_error_t sock_error;
    /** \brief More of it, as each ebisu_sock_error_t says, or 0. */
    long sock_error_detail;
} ebisu_http_response_t;

/** \brief An HTTP client. See struct ebisu_http_t. */
typedef struct ebisu_http_t ebisu_http_t;

/** \brief What an HTTP client does. */
typedef struct ebisu_http_ops_t {
    /**
     * \brief Performs a request, and returns once its response has been read
     * or it has failed.
     *
     * One request at a time: a client isn't called again before perform
     * returns. Whether it keeps a connection for the next request is its own
     * business.
     *
     * \param [in] self The client.
     * \param [in] request The request.
     * \param [in] handler What it calls.
     * \param [out] out_response What it says of the request, filled whatever
     * it returns.
     * \return How the request ended.
     */
    ebisu_http_code_t (*perform)(
            ebisu_http_t* self,
            const ebisu_http_request_t* request,
            const ebisu_http_handler_t* handler,
            ebisu_http_response_t* out_response);
} ebisu_http_ops_t;

/** \brief An HTTP client.
 *
 * Embed it in the struct holding the client's state, as ebisu_object.h
 * shows.
 */
struct ebisu_http_t {
    const ebisu_http_ops_t* ops; /**< \brief What the client does. */
};

#ifdef __cplusplus
}
#endif

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC visibility pop
#endif

#endif /* EBISU_HTTP_H */
/* vim:set ts=4 sts=4 sw=4 et fenc=UTF-8 ff=unix: */
