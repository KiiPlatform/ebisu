/**
 * \file ebisu_curl.h
 * An HTTP client over libcurl, for a platform that has it: an ebisu_http_t,
 * as core's ebisu_http.h describes, which kii and tio take in place of khc.
 *
 * It performs each request on an easy handle of the application's, which keeps
 * what the application set on it, such as the CA to verify servers against, a
 * proxy, or the TLS versions it allows, and the connection, for the next
 * request to the same server. The application calls curl_global_init() before
 * it, as libcurl asks, and needs libcurl 7.54.0 or later.
 */
#ifndef EBISU_CURL_H
#define EBISU_CURL_H

#include <curl/curl.h>
#include <ebisu_http.h>

/* The library is compiled with hidden visibility, so what this header declares
   is exactly what a shared object built from it exports. */
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC visibility push(default)
#endif

#ifdef __cplusplus
extern "C"
{
#endif

/** \brief An HTTP client over libcurl. */
typedef struct ebisu_curl_http_t {
    /** \brief The client, as an ebisu_http_t. */
    ebisu_http_t base;
    CURL* _curl; /**< \private */
} ebisu_curl_http_t;

/**
 * \brief Sets up the client on an easy handle.
 *
 * Each request sets on the handle what it is: its URL, method, headers and
 * body, the callbacks that hand over the response, and its timeout. It also
 * has libcurl follow no redirect, as the body is given only once, and leave
 * out the proxy's response to CONNECT, which isn't the server's. What else the
 * application set stays as it set it, so it isn't to set those, nor use the
 * handle for anything else while the client is in use.
 *
 * Its timeouts are without signals, CURLOPT_NOSIGNAL, which the application's
 * other threads would get. So the request's timeout bounds looking the host up
 * only where libcurl has a resolver of its own that it can stop, its threaded
 * one or c-ares: where `curl -V` says AsynchDNS. With the system's resolver
 * alone, a lookup takes as long as the C library's does, as /etc/resolv.conf's
 * timeout and attempts say on Linux: the request's timeout, which counts from
 * its start, ends the request only once the lookup has returned.
 *
 * \param [out] http The client.
 * \param [in] curl The easy handle, from curl_easy_init(), which has to
 * outlive the client.
 */
void ebisu_curl_http_init(ebisu_curl_http_t* http, CURL* curl);

#ifdef __cplusplus
}
#endif

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC visibility pop
#endif

#endif /* EBISU_CURL_H */
/* vim:set ts=4 sts=4 sw=4 et fenc=UTF-8 ff=unix: */
