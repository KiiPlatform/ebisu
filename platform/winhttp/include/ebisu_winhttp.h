/**
 * \file ebisu_winhttp.h
 * An HTTP client over WinHTTP, Windows' own: an ebisu_http_t, as core's
 * ebisu_http.h describes, which kii and tio take in place of khc.
 *
 * It performs each request in a WinHTTP session of the application's, which
 * keeps what the application set on it, such as the proxy, the user agent and
 * the TLS versions it allows, and its connections, for the next request to the
 * same server. WinHTTP verifies servers against Windows' certificate store.
 *
 * Where it isn't as ebisu_http.h has it:
 * - The method, host, path and headers of a request are ASCII, and the path
 *   has no backslash, or the request fails with EBISU_HTTP_ERR_FAIL, nothing
 *   sent: WinHTTP takes them as UTF-16 and doesn't say how it writes them, and
 *   it sends a backslash in the path as a slash.
 * - A response's headers reach on_header as WinHTTP gives them: in its order,
 *   which isn't always the server's, and converted from the system's code
 *   page, so that bytes beyond ASCII may not be as the server sent them.
 * - An interim response reaches on_response, but none of its headers reach
 *   on_header: WinHTTP keeps no interim response's headers.
 * - A connection closed before the final response, whether an interim one
 *   came or none, is EBISU_HTTP_ERR_INVALID_RESPONSE, not EBISU_HTTP_ERR_RECV:
 *   WinHTTP says the same of it as of a response that isn't one.
 * - After EBISU_HTTP_ERR_CONNECT, ebisu_http_response_t::sock_error_detail is
 *   0 for EBISU_SOCK_ERROR_DNS and EBISU_SOCK_ERROR_CONNECT, as WinHTTP
 *   doesn't say the system's error. For EBISU_SOCK_ERROR_VERIFY it is
 *   WinHTTP's WINHTTP_CALLBACK_STATUS_FLAG_* flags of why the certificate was
 *   refused, or its ERROR_WINHTTP_SECURE_* error, and for
 *   EBISU_SOCK_ERROR_TLS its error.
 *
 * WinHTTP is in Windows from Windows XP SP1 on. A body of unknown length,
 * sent chunked, needs Windows Vista or later.
 */
#ifndef EBISU_WINHTTP_H
#define EBISU_WINHTTP_H

#include <ebisu_http.h>

#include <windows.h>
#include <winhttp.h>

/* The library is compiled with hidden visibility, so what this header declares
   is exactly what a shared object built from it exports. */
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC visibility push(default)
#endif

#ifdef __cplusplus
extern "C"
{
#endif

/** \brief An HTTP client over WinHTTP. */
typedef struct ebisu_winhttp_http_t {
    /** \brief The client, as an ebisu_http_t. */
    ebisu_http_t base;
    HINTERNET _session; /**< \private */
} ebisu_winhttp_http_t;

/**
 * \brief Sets up the client on a WinHTTP session.
 *
 * Each request opens a connection handle and a request handle of the session,
 * and closes them when it ends. On the request handle it sets what the request
 * is, and has WinHTTP follow no redirect, as the body is given only once, and
 * keep no cookies and answer no authentication challenge, so that each
 * response reaches the handler as it came. It sets its status callback on the
 * request handle, in place of any the application set on the session.
 *
 * Each of the session's timeouts, to resolve the host, to connect, to send, to
 * receive and to receive a response's head, bounds each step of a request as
 * WinHTTP takes it, and each is cut to what is left of the request's
 * ebisu_http_request_t::timeout_ms. A request without one has the session's
 * alone: WinHTTP's own, unless the application set others, are 60 seconds to
 * connect, and 30 to send, to receive and to receive a response's head.
 *
 * WinHTTP checks those timeouts at times of its own: a server that doesn't
 * answer has the request end at WinHTTP's first check after the timeout. On
 * Windows Server 2025, where it checks every 4 seconds, a request of 300 ms
 * ends after 4 seconds, and one of 5 seconds after 8. The client can't end a
 * request sooner: closing a request's handle ends an asynchronous request,
 * and WinHTTP's documentation has it never done to a synchronous one, as the
 * client's are.
 *
 * The client takes no asynchronous session, which would let it end a request
 * at its timeout. Where a request has to end then, khc over the Schannel
 * socket does as long as it waits for the server: it waits with the socket's
 * recv_wait, and ends the request within a turn of 100 milliseconds of its
 * timeout, as khc_set_timeout_ms() has it.
 *
 * \param [out] http The client.
 * \param [in] session The session, from WinHttpOpen() without
 * WINHTTP_FLAG_ASYNC, which has to outlive the client. The application closes
 * it once it is done with the client, and isn't to use it for anything else
 * while a request is performed.
 */
void ebisu_winhttp_http_init(ebisu_winhttp_http_t* http, HINTERNET session);

#ifdef __cplusplus
}
#endif

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC visibility pop
#endif

#endif /* EBISU_WINHTTP_H */
/* vim:set ts=4 sts=4 sw=4 et fenc=UTF-8 ff=unix: */
