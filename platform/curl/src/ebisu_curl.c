#include "ebisu_curl.h"

#include <ebisu_object.h>

#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* A request, while libcurl performs it. */
typedef struct {
    const ebisu_http_request_t* request;
    const ebisu_http_handler_t* handler;
    /* How much of the body read_body has given. */
    size_t given;
    /* The status of the response that started last, or 0. */
    uint16_t status;
    /* Why a callback stopped the request, if one did. */
    ebisu_http_code_t stopped;
} _request_t;

/* Whether text can stand in the request line, or be the Host header's value:
 * at least a character, with no space, CR, LF or other control character. */
static bool _is_request_text(const char* text)
{
    if (text[0] == '\0') {
        return false;
    }
    for (const char* c = text; *c != '\0'; ++c) {
        if ((unsigned char)*c <= 0x20 || (unsigned char)*c == 0x7f) {
            return false;
        }
    }
    return true;
}

/* The headers as libcurl takes them, a line each, and "Expect:", which has it
 * send the body without waiting for 100 Continue first. */
static ebisu_http_code_t _headers(const ebisu_http_request_t* request,
        struct curl_slist** out_list)
{
    *out_list = NULL;
    const size_t length = request->headers != NULL ? request->headers_length : 0;
    char* lines = malloc(length + 1);
    if (lines == NULL) {
        return EBISU_HTTP_ERR_ALLOCATION;
    }
    if (length > 0) {
        memcpy(lines, request->headers, length);
    }
    lines[length] = '\0';
    struct curl_slist* list = NULL;
    ebisu_http_code_t res = EBISU_HTTP_OK;
    size_t start = 0;
    while (start < length && res == EBISU_HTTP_OK) {
        // A line ends with its CRLF, and holds no other CR, LF or NUL.
        size_t end = start;
        while (end < length && lines[end] != '\r' && lines[end] != '\n' && lines[end] != '\0') {
            ++end;
        }
        if (end == start || end + 1 >= length || lines[end] != '\r' || lines[end + 1] != '\n') {
            res = EBISU_HTTP_ERR_FAIL;
            break;
        }
        lines[end] = '\0';
        struct curl_slist* appended = curl_slist_append(list, &lines[start]);
        if (appended == NULL) {
            res = EBISU_HTTP_ERR_ALLOCATION;
            break;
        }
        list = appended;
        start = end + 2;
    }
    if (res == EBISU_HTTP_OK) {
        struct curl_slist* appended = curl_slist_append(list, "Expect:");
        if (appended == NULL) {
            res = EBISU_HTTP_ERR_ALLOCATION;
        } else {
            list = appended;
        }
    }
    free(lines);
    if (res != EBISU_HTTP_OK) {
        curl_slist_free_all(list);
        return res;
    }
    *out_list = list;
    return EBISU_HTTP_OK;
}

static size_t _read(char* buffer, size_t size, size_t count, void* userdata)
{
    _request_t* r = (_request_t*)userdata;
    const size_t room = size * count;
    size_t length = 0;
    if (!r->handler->read_body(buffer, room, &length, r->handler->userdata) || length > room) {
        r->stopped = EBISU_HTTP_ERR_READ_CALLBACK;
        return CURL_READFUNC_ABORT;
    }
    const size_t body_length = r->request->body_length;
    if (body_length != EBISU_HTTP_BODY_LENGTH_UNKNOWN &&
            (length > body_length - r->given || (length == 0 && r->given < body_length))) {
        // More than the body is, or less: libcurl has sent its length.
        r->stopped = EBISU_HTTP_ERR_READ_CALLBACK;
        return CURL_READFUNC_ABORT;
    }
    r->given += length;
    return length;
}

/* "HTTP/<version> <status> ...": the status, or 0 if it isn't one. */
static uint16_t _status(const char* line, size_t length)
{
    const char* space = memchr(line, ' ', length);
    if (space == NULL) {
        return 0;
    }
    const size_t at = (size_t)(space - line) + 1;
    if (length < at + 3) {
        return 0;
    }
    uint16_t status = 0;
    for (size_t i = at; i < at + 3; ++i) {
        if (line[i] < '0' || line[i] > '9') {
            return 0;
        }
        status = (uint16_t)(status * 10 + (uint16_t)(line[i] - '0'));
    }
    if (length > at + 3 && line[at + 3] != ' ' && line[at + 3] != '\r') {
        return 0;
    }
    return status >= 100 ? status : 0;
}

/* Each line of each response's head: a status line, a header, or the empty
 * line that ends them. */
static size_t _header(char* data, size_t size, size_t count, void* userdata)
{
    _request_t* r = (_request_t*)userdata;
    const size_t length = size * count;
    size_t line = length;
    if (line > 0 && data[line - 1] == '\n') {
        --line;
    }
    if (line > 0 && data[line - 1] == '\r') {
        --line;
    }
    if (line == 0) {
        return length;
    }
    if (line >= 5 && memcmp(data, "HTTP/", 5) == 0) {
        const uint16_t status = _status(data, line);
        if (status == 0) {
            r->stopped = EBISU_HTTP_ERR_INVALID_RESPONSE;
            return 0;
        }
        r->status = status;
        if (!r->handler->on_response(status, r->handler->userdata)) {
            r->stopped = EBISU_HTTP_ERR_HEADER_CALLBACK;
            return 0;
        }
        return length;
    }
    if (!r->handler->on_header(data, line, r->handler->userdata)) {
        r->stopped = EBISU_HTTP_ERR_HEADER_CALLBACK;
        return 0;
    }
    return length;
}

static size_t _body(char* data, size_t size, size_t count, void* userdata)
{
    _request_t* r = (_request_t*)userdata;
    const size_t length = size * count;
    if (length > 0 && !r->handler->on_body(data, length, r->handler->userdata)) {
        r->stopped = EBISU_HTTP_ERR_BODY_CALLBACK;
        return 0;
    }
    return length;
}

/* How libcurl's result is one of ebisu_http.h's, and why, as the socket
 * would say it. */
static ebisu_http_code_t _code(CURL* curl, CURLcode res, ebisu_http_response_t* out)
{
    long os_errno = 0;
    curl_easy_getinfo(curl, CURLINFO_OS_ERRNO, &os_errno);
    switch (res) {
        case CURLE_OK:
            return EBISU_HTTP_OK;
        case CURLE_COULDNT_RESOLVE_HOST:
        case CURLE_COULDNT_RESOLVE_PROXY:
            out->sock_error = EBISU_SOCK_ERROR_DNS;
            return EBISU_HTTP_ERR_CONNECT;
        case CURLE_COULDNT_CONNECT:
            out->sock_error = EBISU_SOCK_ERROR_CONNECT;
            out->sock_error_detail = os_errno;
            return EBISU_HTTP_ERR_CONNECT;
        case CURLE_SSL_CONNECT_ERROR:
            out->sock_error = EBISU_SOCK_ERROR_TLS;
            return EBISU_HTTP_ERR_CONNECT;
        case CURLE_PEER_FAILED_VERIFICATION: {
            long verify = 0;
            curl_easy_getinfo(curl, CURLINFO_SSL_VERIFYRESULT, &verify);
            out->sock_error = EBISU_SOCK_ERROR_VERIFY;
            out->sock_error_detail = verify;
            return EBISU_HTTP_ERR_CONNECT;
        }
        case CURLE_OPERATION_TIMEDOUT:
            return EBISU_HTTP_ERR_TIMEOUT;
        case CURLE_SEND_ERROR:
        case CURLE_SEND_FAIL_REWIND:
            out->sock_error = EBISU_SOCK_ERROR_CLOSED;
            out->sock_error_detail = os_errno;
            return EBISU_HTTP_ERR_SEND;
        case CURLE_RECV_ERROR:
            // As libcurl says of a chunk size that isn't one too, which no
            // error of the system's goes with.
            if (os_errno == 0) {
                return EBISU_HTTP_ERR_INVALID_RESPONSE;
            }
            out->sock_error = EBISU_SOCK_ERROR_CLOSED;
            out->sock_error_detail = os_errno;
            return EBISU_HTTP_ERR_RECV;
        case CURLE_GOT_NOTHING:
        case CURLE_PARTIAL_FILE:
            out->sock_error = EBISU_SOCK_ERROR_CLOSED;
            out->sock_error_detail = os_errno;
            return EBISU_HTTP_ERR_RECV;
        case CURLE_OUT_OF_MEMORY:
            return EBISU_HTTP_ERR_ALLOCATION;
        case CURLE_WEIRD_SERVER_REPLY:
        case CURLE_HTTP2:
        case CURLE_HTTP2_STREAM:
        case CURLE_BAD_CONTENT_ENCODING:
            return EBISU_HTTP_ERR_INVALID_RESPONSE;
        case CURLE_UNSUPPORTED_PROTOCOL: {
            // As libcurl says of a response that isn't HTTP's, as HTTP/0.9,
            // once the request has gone, and of a scheme it doesn't have
            // before.
            long sent = 0;
            curl_easy_getinfo(curl, CURLINFO_REQUEST_SIZE, &sent);
            return sent > 0 ? EBISU_HTTP_ERR_INVALID_RESPONSE : EBISU_HTTP_ERR_FAIL;
        }
        case CURLE_URL_MALFORMAT:
        case CURLE_SSL_CACERT_BADFILE:
        case CURLE_SSL_CERTPROBLEM:
            return EBISU_HTTP_ERR_FAIL;
        case CURLE_ABORTED_BY_CALLBACK:
            return EBISU_HTTP_ERR_CANCELLED;
        default:
            out->sock_error = EBISU_SOCK_ERROR_OTHER;
            out->sock_error_detail = os_errno;
            return EBISU_HTTP_ERR_RECV;
    }
}

static ebisu_http_code_t _perform(
        ebisu_http_t* self,
        const ebisu_http_request_t* request,
        const ebisu_http_handler_t* handler,
        ebisu_http_response_t* out_response)
{
    ebisu_curl_http_t* http = EBISU_CONTAINER_OF(self, ebisu_curl_http_t, base);
    out_response->status = 0;
    out_response->header_skipped = false;
    out_response->sock_error = EBISU_SOCK_ERROR_NONE;
    out_response->sock_error_detail = 0;
    if (http->_curl == NULL || request->method == NULL || request->host == NULL ||
            request->path == NULL || handler->on_response == NULL ||
            handler->on_header == NULL || handler->on_body == NULL ||
            (request->headers == NULL && request->headers_length > 0)) {
        return EBISU_HTTP_ERR_FAIL;
    }
    if (!_is_request_text(request->method) || !_is_request_text(request->host) ||
            request->path[0] != '/' || !_is_request_text(request->path)) {
        return EBISU_HTTP_ERR_FAIL;
    }

    // An IPv6 address goes in brackets, as the URL has it.
    const bool literal = strchr(request->host, ':') != NULL;
    const char* scheme = request->tls ? "https" : "http";
    const size_t url_size = strlen(scheme) + strlen("://[]:65535") + strlen(request->host) +
        strlen(request->path) + 1;
    char* url = malloc(url_size);
    if (url == NULL) {
        return EBISU_HTTP_ERR_ALLOCATION;
    }
    if (request->port != 0) {
        snprintf(url, url_size, "%s://%s%s%s:%u%s", scheme, literal ? "[" : "", request->host,
                literal ? "]" : "", (unsigned)request->port, request->path);
    } else {
        snprintf(url, url_size, "%s://%s%s%s%s", scheme, literal ? "[" : "", request->host,
                literal ? "]" : "", request->path);
    }
    struct curl_slist* headers = NULL;
    ebisu_http_code_t res = _headers(request, &headers);
    if (res != EBISU_HTTP_OK) {
        free(url);
        return res;
    }

    _request_t r;
    r.request = request;
    r.handler = handler;
    r.given = 0;
    r.status = 0;
    r.stopped = EBISU_HTTP_OK;
    CURL* curl = http->_curl;
    // Back to a GET without a body, which a request before may have changed,
    // before what this one is.
    curl_easy_setopt(curl, CURLOPT_HTTPGET, 1L);
    curl_easy_setopt(curl, CURLOPT_URL, url);
    curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, request->method);
    if (strcmp(request->method, "HEAD") == 0) {
        curl_easy_setopt(curl, CURLOPT_NOBODY, 1L);
    }
    if (handler->read_body != NULL) {
        curl_easy_setopt(curl, CURLOPT_UPLOAD, 1L);
        curl_easy_setopt(curl, CURLOPT_READFUNCTION, _read);
        curl_easy_setopt(curl, CURLOPT_READDATA, &r);
        curl_easy_setopt(curl, CURLOPT_INFILESIZE_LARGE,
                request->body_length == EBISU_HTTP_BODY_LENGTH_UNKNOWN ?
                (curl_off_t)-1 : (curl_off_t)request->body_length);
    }
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, _header);
    curl_easy_setopt(curl, CURLOPT_HEADERDATA, &r);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, _body);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &r);
    // A long of 32 bits holds some 24 days of milliseconds.
    curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS,
            request->timeout_ms > (uint32_t)LONG_MAX ? LONG_MAX : (long)request->timeout_ms);
    // The body is given once, so a redirect, which would send it again, is a
    // response like any other.
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);
    curl_easy_setopt(curl, CURLOPT_SUPPRESS_CONNECT_HEADERS, 1L);
    // Timeouts without signals, which the application's other threads
    // would get.
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    // libcurl keeps copies of the URL and the method, not of the headers.
    free(url);
    const CURLcode performed = curl_easy_perform(curl);
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, NULL);
    curl_slist_free_all(headers);

    out_response->status = r.status >= 200 ? r.status : 0;
    if (r.stopped != EBISU_HTTP_OK) {
        return r.stopped;
    }
    res = _code(curl, performed, out_response);
    if (res == EBISU_HTTP_OK && out_response->status == 0) {
        return EBISU_HTTP_ERR_INVALID_RESPONSE;
    }
    return res;
}

static const ebisu_http_ops_t _ops = { _perform };

void ebisu_curl_http_init(ebisu_curl_http_t* http, CURL* curl)
{
    http->base.ops = &_ops;
    http->_curl = curl;
}
/* vim:set ts=4 sts=4 sw=4 et fenc=UTF-8 ff=unix: */
