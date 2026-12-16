/**
 * @file ebisu_zephyr_http.h
 * @brief An HTTP client over Zephyr's, for kii and tio in place of khc.
 *
 * An ebisu_http_t, as core's ebisu_http.h describes, over Zephyr's HTTP
 * client, http_client_req() of CONFIG_HTTP_CLIENT, which writes the request
 * and reads the response with Zephyr's http_parser, over a socket of Zephyr's:
 * a TLS one, of an ebisu_zephyr_tls_t, for HTTPS. Built with
 * CONFIG_EBISU_ZEPHYR_HTTP, which CONFIG_HTTP_CLIENT turns on.
 */
#ifndef EBISU_ZEPHYR_HTTP_H
#define EBISU_ZEPHYR_HTTP_H

#include <ebisu_http.h>
#include <ebisu_log.h>
#include <ebisu_zephyr.h>

#include <zephyr/net/http/client.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * \brief An HTTP client over Zephyr's.
 *
 * Each request is HTTP/1.1, of the methods Zephyr's client has: GET, HEAD,
 * POST, PUT, PATCH, DELETE and OPTIONS. Its head is the request line and
 * Host, which Zephyr's client writes, then the request's headers, and the
 * body's length, or Transfer-Encoding: chunked for a body of unknown length,
 * or Content-Length: 0 for a POST, PUT or PATCH without one, as khc frames it.
 * read_body is asked for the body as it is sent, into the buffer the client
 * is given.
 *
 * The response is read into the buffer the client is given, and parsed as it
 * comes: each header goes to on_header whole, put together in the header
 * buffer the client is given, or, longer than it, is skipped, as
 * header_skipped says, and the body to on_body without its framing. A 1xx
 * response, which Zephyr's client takes for the whole response, fails the
 * request with EBISU_HTTP_ERR_INVALID_RESPONSE, after on_response: kii and
 * tio send no request that asks for one.
 *
 * The client keeps the connection for the next request to the same host,
 * port and scheme, unless the response said to close it, or the request
 * failed. Before it sends on a kept connection, it checks that the server
 * hasn't closed it, and, if the server closes it before it answers, the
 * request goes again on a new one, if read_body hasn't been asked for the
 * body yet.
 *
 * The request's timeout bounds connecting to plain HTTP, and, from there,
 * sending the request and reading the response, as http_client_req() does;
 * not looking the host up, which CONFIG_NET_SOCKETS_DNS_TIMEOUT bounds, nor
 * a TLS socket's connect and handshake, which Zephyr's settings bound, as
 * ebisu_zephyr_tls_init_options() says.
 *
 * A callback that returns false stops the request from Zephyr 4.2 on, which
 * lets the response's callback stop Zephyr's client; before, whose client
 * can't be stopped, the rest of the response is read and dropped,
 * and the request returns as it would have: the client calls no callback
 * after one returned false.
 *
 * Initialize with ebisu_zephyr_http_init().
 */
typedef struct ebisu_zephyr_http_t {
    ebisu_http_t base; /**< \brief What ebisu is given. */
    const ebisu_zephyr_tls_t* _tls; /**< \private */
    char* _buffer; /**< \private */
    size_t _buffer_size; /**< \private */
    char* _header; /**< \private */
    size_t _header_size; /**< \private */
    unsigned int _to_connect; /**< \private */
    ebisu_logger_t* _logger; /**< \private */
    /** \private The connection kept, or -1, and where it goes. */
    int _socket;
    char _host[64]; /**< \private */
    uint16_t _port; /**< \private */
    bool _socket_tls; /**< \private */
    /** \private Zephyr's request, which holds its parser. */
    struct http_request _request;
} ebisu_zephyr_http_t;

/**
 * \brief Sets the client up, without a connection.
 *
 * \param [out] http The client.
 * \param [in] tls The TLS configuration of HTTPS's connections, which has to
 * outlive the client, or NULL for none, which fails a request over TLS with
 * EBISU_HTTP_ERR_FAIL.
 * \param [in] buffer Where the response is read into, and the request's body
 * read, which has to outlive the client: 1 KB does, Zephyr's client failing a
 * response with EBISU_HTTP_ERR_TOO_LARGE_DATA only where it can't parse what
 * the buffer holds.
 * \param [in] buffer_size Its size, more than 0.
 * \param [in] header Where each header of a response is put together, which
 * has to outlive the client: the longest that reaches on_header, of those
 * kii reads, 256 bytes.
 * \param [in] header_size Its size, more than 0.
 */
void ebisu_zephyr_http_init(ebisu_zephyr_http_t* http, const ebisu_zephyr_tls_t* tls,
        char* buffer, size_t buffer_size, char* header, size_t header_size);

/**
 * \brief Sets how long connecting to each of a host's addresses may take,
 * over plain HTTP: see ebisu_zephyr_tcp_socket_set_connect_timeout().
 *
 * \param [out] http The client.
 * \param [in] seconds 0, as the client starts, for only the request's
 * timeout to bound it.
 */
void ebisu_zephyr_http_set_connect_timeout(ebisu_zephyr_http_t* http, unsigned int seconds);

/**
 * \brief Sets where the client's diagnostics go: why a connection or a
 * request failed, at EBISU_LOG_ERROR, and its connections', as
 * ebisu_zephyr_tcp_socket_set_logger() says.
 *
 * \param [out] http The client.
 * \param [in] logger The logger, which has to outlive the client, or NULL, as
 * the client starts, for nowhere.
 */
void ebisu_zephyr_http_set_logger(ebisu_zephyr_http_t* http, ebisu_logger_t* logger);

/**
 * \brief Closes the connection kept, if any. The client is used again as it
 * is, and connects for its next request.
 *
 * \param [in,out] http The client.
 */
void ebisu_zephyr_http_close(ebisu_zephyr_http_t* http);

#ifdef __cplusplus
}
#endif

#endif /* EBISU_ZEPHYR_HTTP_H */
/* vim:set ts=4 sts=4 sw=4 et fenc=UTF-8 ff=unix: */
