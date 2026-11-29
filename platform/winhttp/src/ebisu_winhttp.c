#include "ebisu_winhttp.h"

#include <ebisu_object.h>

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The most interim responses a request keeps, for on_response: more makes a
 * response the client can't read. */
#define INTERIM_MAX 8

/* How much of the body each read_body and on_body call takes at most. */
#define BUFFER_SIZE 4096

/* Room in the buffer before and after a chunk of the body, for its size in
 * hex and the CRLFs that frame it: "FFFFFFFFFFFFFFFF\r\n" and "\r\n". */
#define CHUNK_HEAD 18
#define CHUNK_TAIL 2

/* What a request is doing, for what a failure of WinHTTP's is. */
typedef enum {
    STEP_CONNECTING,
    STEP_SENDING,
    STEP_RECEIVING
} _step_t;

/* A request, while WinHTTP performs it. */
typedef struct {
    const ebisu_http_request_t* request;
    const ebisu_http_handler_t* handler;
    HINTERNET handle;
    /* When the request runs out of time, by GetTickCount64(), or 0 for no
     * limit. */
    ULONGLONG deadline;
    /* The session's timeouts as the request took them, which each step's are
     * cut from: 0 for none. */
    DWORD timeouts[5];
    /* What the status callback, which WinHTTP may call from another thread,
     * keeps: the interim responses' status codes, how many of them, and
     * whether more came, and why a certificate was refused. */
    uint16_t interim[INTERIM_MAX];
    volatile LONG interim_count;
    volatile LONG interim_lost;
    volatile LONG secure_flags;
} _request_t;

/* Each timeout the session has, which a request's cuts to what is left of
 * its own. */
static const DWORD _timeout_options[5] = {
    WINHTTP_OPTION_RESOLVE_TIMEOUT,
    WINHTTP_OPTION_CONNECT_TIMEOUT,
    WINHTTP_OPTION_SEND_TIMEOUT,
    WINHTTP_OPTION_RECEIVE_TIMEOUT,
    WINHTTP_OPTION_RECEIVE_RESPONSE_TIMEOUT
};

/* Whether text can stand in the request line, or be the host: at least a
 * character, all ASCII, with no space, CR, LF or other control character. */
static bool _is_request_text(const char* text)
{
    if (text[0] == '\0') {
        return false;
    }
    for (const char* c = text; *c != '\0'; ++c) {
        if ((unsigned char)*c <= 0x20 || (unsigned char)*c >= 0x7f) {
            return false;
        }
    }
    return true;
}

/* Whether the headers are lines each ending with its CRLF, of ASCII with no
 * other CR, LF or NUL, and none empty. */
static bool _are_headers(const char* headers, size_t length)
{
    size_t start = 0;
    while (start < length) {
        size_t end = start;
        while (end < length && headers[end] != '\r' && headers[end] != '\n' &&
                headers[end] != '\0') {
            if ((unsigned char)headers[end] >= 0x80) {
                return false;
            }
            ++end;
        }
        if (end == start || end + 1 >= length || headers[end] != '\r' ||
                headers[end + 1] != '\n') {
            return false;
        }
        start = end + 2;
    }
    return true;
}

/* ASCII as UTF-16, terminated, from the heap, with room for extra more
 * characters, or NULL. */
static WCHAR* _widen(const char* text, size_t length, size_t extra)
{
    WCHAR* wide = malloc((length + extra + 1) * sizeof(WCHAR));
    if (wide == NULL) {
        return NULL;
    }
    for (size_t i = 0; i < length; ++i) {
        wide[i] = (WCHAR)(unsigned char)text[i];
    }
    wide[length] = 0;
    return wide;
}

/* Keeps what WinHTTP says of the interim responses and of a certificate it
 * refused. It may be called from another thread than the request's, and
 * while the request's own call into WinHTTP is still running: it only keeps
 * what it is told, for the request to hand over once that call returns. */
static void CALLBACK _on_status(HINTERNET handle, DWORD_PTR context, DWORD status,
        LPVOID info, DWORD length)
{
    (void)handle;
    _request_t* r = (_request_t*)context;
    if (r == NULL || info == NULL || length < sizeof(DWORD)) {
        return;
    }
    if (status == WINHTTP_CALLBACK_STATUS_INTERMEDIATE_RESPONSE) {
        const LONG count = r->interim_count;
        if (count < INTERIM_MAX) {
            const DWORD code = *(const DWORD*)info;
            r->interim[count] = code <= 999 ? (uint16_t)code : 0;
            InterlockedExchange(&r->interim_count, count + 1);
        } else {
            InterlockedExchange(&r->interim_lost, 1);
        }
    } else if (status == WINHTTP_CALLBACK_STATUS_SECURE_FAILURE) {
        InterlockedOr(&r->secure_flags, (LONG)*(const DWORD*)info);
    }
}

/* Cuts each of the session's timeouts to what is left of the request's, for
 * the next step: false if nothing is. */
static bool _bound_step(_request_t* r)
{
    if (r->deadline == 0) {
        return true;
    }
    const ULONGLONG now = GetTickCount64();
    if (now >= r->deadline) {
        return false;
    }
    const ULONGLONG left = r->deadline - now;
    const DWORD bound = left > 0x7fffffffu ? 0x7fffffffu : (DWORD)left;
    for (size_t i = 0; i < sizeof(_timeout_options) / sizeof(_timeout_options[0]); ++i) {
        DWORD timeout = r->timeouts[i] == 0 || r->timeouts[i] > bound ? bound : r->timeouts[i];
        WinHttpSetOption(r->handle, _timeout_options[i], &timeout, sizeof(timeout));
    }
    return true;
}

/* How a failure of WinHTTP's, GetLastError()'s, in a step of the request is
 * one of ebisu_http.h's, and why, as the socket would say it. */
static ebisu_http_code_t _code(_request_t* r, DWORD error, _step_t step,
        ebisu_http_response_t* out)
{
    switch (error) {
        case ERROR_WINHTTP_NAME_NOT_RESOLVED:
            out->sock_error = EBISU_SOCK_ERROR_DNS;
            return EBISU_HTTP_ERR_CONNECT;
        case ERROR_WINHTTP_CANNOT_CONNECT:
            out->sock_error = EBISU_SOCK_ERROR_CONNECT;
            return EBISU_HTTP_ERR_CONNECT;
        case ERROR_WINHTTP_TIMEOUT:
        // As wine's WinHTTP says it.
        case WSAETIMEDOUT:
            return EBISU_HTTP_ERR_TIMEOUT;
        case ERROR_WINHTTP_SECURE_FAILURE: {
            // Its status callback says why, if it was the certificate.
            const DWORD flags = (DWORD)InterlockedCompareExchange(&r->secure_flags, 0, 0);
            const DWORD certificate = WINHTTP_CALLBACK_STATUS_FLAG_CERT_REV_FAILED |
                WINHTTP_CALLBACK_STATUS_FLAG_INVALID_CERT |
                WINHTTP_CALLBACK_STATUS_FLAG_CERT_REVOKED |
                WINHTTP_CALLBACK_STATUS_FLAG_INVALID_CA |
                WINHTTP_CALLBACK_STATUS_FLAG_CERT_CN_INVALID |
                WINHTTP_CALLBACK_STATUS_FLAG_CERT_DATE_INVALID |
                WINHTTP_CALLBACK_STATUS_FLAG_CERT_WRONG_USAGE;
            if ((flags & certificate) != 0) {
                out->sock_error = EBISU_SOCK_ERROR_VERIFY;
                out->sock_error_detail = (long)(flags & certificate);
            } else {
                out->sock_error = EBISU_SOCK_ERROR_TLS;
                out->sock_error_detail = (long)error;
            }
            return EBISU_HTTP_ERR_CONNECT;
        }
        case ERROR_WINHTTP_SECURE_CERT_DATE_INVALID:
        case ERROR_WINHTTP_SECURE_CERT_CN_INVALID:
        case ERROR_WINHTTP_SECURE_INVALID_CA:
        case ERROR_WINHTTP_SECURE_CERT_REV_FAILED:
        case ERROR_WINHTTP_SECURE_INVALID_CERT:
        case ERROR_WINHTTP_SECURE_CERT_REVOKED:
        case ERROR_WINHTTP_SECURE_CERT_WRONG_USAGE:
            out->sock_error = EBISU_SOCK_ERROR_VERIFY;
            out->sock_error_detail = (long)error;
            return EBISU_HTTP_ERR_CONNECT;
        case ERROR_WINHTTP_SECURE_CHANNEL_ERROR:
        case ERROR_WINHTTP_CLIENT_AUTH_CERT_NEEDED:
            out->sock_error = EBISU_SOCK_ERROR_TLS;
            out->sock_error_detail = (long)error;
            return EBISU_HTTP_ERR_CONNECT;
        case ERROR_WINHTTP_CONNECTION_ERROR:
            // A connection there was: as WinHttpSendRequest() connects, it
            // failed sending the request.
            out->sock_error = EBISU_SOCK_ERROR_CLOSED;
            return step == STEP_RECEIVING ? EBISU_HTTP_ERR_RECV : EBISU_HTTP_ERR_SEND;
        case ERROR_WINHTTP_INVALID_SERVER_RESPONSE:
            return EBISU_HTTP_ERR_INVALID_RESPONSE;
        case ERROR_WINHTTP_HEADER_SIZE_OVERFLOW:
        case ERROR_WINHTTP_HEADER_COUNT_EXCEEDED:
            return EBISU_HTTP_ERR_TOO_LARGE_DATA;
        case ERROR_NOT_ENOUGH_MEMORY:
        case ERROR_OUTOFMEMORY:
            return EBISU_HTTP_ERR_ALLOCATION;
        case ERROR_WINHTTP_OPERATION_CANCELLED:
            return EBISU_HTTP_ERR_CANCELLED;
        case ERROR_WINHTTP_INVALID_URL:
        case ERROR_WINHTTP_UNRECOGNIZED_SCHEME:
        case ERROR_WINHTTP_INVALID_HEADER:
        case ERROR_WINHTTP_INCORRECT_HANDLE_TYPE:
        case ERROR_WINHTTP_INCORRECT_HANDLE_STATE:
        case ERROR_INVALID_PARAMETER:
        case ERROR_INVALID_HANDLE:
            return EBISU_HTTP_ERR_FAIL;
        default:
            out->sock_error = EBISU_SOCK_ERROR_OTHER;
            out->sock_error_detail = (long)error;
            return step == STEP_SENDING ? EBISU_HTTP_ERR_SEND :
                step == STEP_RECEIVING ? EBISU_HTTP_ERR_RECV : EBISU_HTTP_ERR_CONNECT;
    }
}

/* "HTTP/<version> <status>[ <reason>]": the status, or 0 if it isn't one. */
static uint16_t _status(const char* line, size_t length)
{
    if (length < 5 || memcmp(line, "HTTP/", 5) != 0) {
        return 0;
    }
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
    if (length > at + 3 && line[at + 3] != ' ') {
        return 0;
    }
    return status >= 100 ? status : 0;
}

/* Whether a header's name, up to its colon, is name, its case aside. */
static bool _is_named(const char* field, size_t length, const char* name)
{
    const size_t name_length = strlen(name);
    if (length <= name_length || field[name_length] != ':') {
        return false;
    }
    for (size_t i = 0; i < name_length; ++i) {
        char c = field[i];
        if (c >= 'A' && c <= 'Z') {
            c = (char)(c - 'A' + 'a');
        }
        if (c != name[i]) {
            return false;
        }
    }
    return true;
}

/* A header's value, without the whitespace around it. */
static void _value(const char* field, size_t length, const char** out_value,
        size_t* out_length)
{
    const char* colon = memchr(field, ':', length);
    size_t start = (size_t)(colon - field) + 1;
    size_t end = length;
    while (start < end && (field[start] == ' ' || field[start] == '\t')) {
        ++start;
    }
    while (end > start && (field[end - 1] == ' ' || field[end - 1] == '\t')) {
        --end;
    }
    *out_value = field + start;
    *out_length = end - start;
}

/* The final response's head as WinHTTP gives it, as bytes from the heap: its
 * status line, then each header, each line ending with CRLF, then an empty
 * line. */
static ebisu_http_code_t _raw_head(_request_t* r, _step_t step, ebisu_http_response_t* out,
        char** out_head, size_t* out_length)
{
    DWORD size = 0;
    WinHttpQueryHeaders(r->handle, WINHTTP_QUERY_RAW_HEADERS_CRLF,
            WINHTTP_HEADER_NAME_BY_INDEX, WINHTTP_NO_OUTPUT_BUFFER, &size,
            WINHTTP_NO_HEADER_INDEX);
    DWORD error = GetLastError();
    if (error != ERROR_INSUFFICIENT_BUFFER) {
        return _code(r, error, step, out);
    }
    WCHAR* wide = malloc(size + sizeof(WCHAR));
    if (wide == NULL) {
        return EBISU_HTTP_ERR_ALLOCATION;
    }
    if (!WinHttpQueryHeaders(r->handle, WINHTTP_QUERY_RAW_HEADERS_CRLF,
                WINHTTP_HEADER_NAME_BY_INDEX, wide, &size, WINHTTP_NO_HEADER_INDEX)) {
        error = GetLastError();
        free(wide);
        return _code(r, error, step, out);
    }
    const int characters = (int)(size / sizeof(WCHAR));
    const int length = characters > 0 ?
        WideCharToMultiByte(CP_ACP, 0, wide, characters, NULL, 0, NULL, NULL) : 0;
    char* head = malloc((size_t)length + 1);
    if (head == NULL) {
        free(wide);
        return EBISU_HTTP_ERR_ALLOCATION;
    }
    if (length > 0) {
        WideCharToMultiByte(CP_ACP, 0, wide, characters, head, length, NULL, NULL);
    }
    head[length] = '\0';
    free(wide);
    *out_head = head;
    *out_length = (size_t)length;
    return EBISU_HTTP_OK;
}

/* Hands over the final response's head, once its status line and headers
 * have been checked: a header that is no header, a Content-Length that can't
 * be read or says two lengths, or one with Transfer-Encoding, leaves where its
 * body ends unknown. The length it says, if it is to be held to, is kept in
 * out_content_length. */
static ebisu_http_code_t _hand_over_head(_request_t* r, const char* head, size_t length,
        ebisu_http_response_t* out, bool* out_has_length, ULONGLONG* out_content_length)
{
    const char* end = head + length;
    const char* line_end = strstr(head, "\r\n");
    if (line_end == NULL) {
        return EBISU_HTTP_ERR_INVALID_RESPONSE;
    }
    const uint16_t status = _status(head, (size_t)(line_end - head));
    if (status == 0) {
        return EBISU_HTTP_ERR_INVALID_RESPONSE;
    }
    bool chunked = false;
    bool has_length = false;
    ULONGLONG content_length = 0;
    for (const char* line = line_end + 2; line < end; ) {
        const char* next = strstr(line, "\r\n");
        const size_t line_length = next != NULL ? (size_t)(next - line) : (size_t)(end - line);
        if (line_length == 0) {
            break;
        }
        if (memchr(line, ':', line_length) == NULL) {
            return EBISU_HTTP_ERR_INVALID_RESPONSE;
        }
        const char* value;
        size_t value_length;
        _value(line, line_length, &value, &value_length);
        if (_is_named(line, line_length, "content-length")) {
            if (value_length == 0 || value_length > 19) {
                return EBISU_HTTP_ERR_INVALID_RESPONSE;
            }
            ULONGLONG said = 0;
            for (size_t i = 0; i < value_length; ++i) {
                if (value[i] < '0' || value[i] > '9') {
                    return EBISU_HTTP_ERR_INVALID_RESPONSE;
                }
                said = said * 10 + (ULONGLONG)(value[i] - '0');
            }
            if (has_length && said != content_length) {
                return EBISU_HTTP_ERR_INVALID_RESPONSE;
            }
            has_length = true;
            content_length = said;
        } else if (_is_named(line, line_length, "transfer-encoding")) {
            chunked = true;
        }
        line = next != NULL ? next + 2 : end;
    }
    // Framing that something else on the way may have read another way
    // (RFC 9112, section 6.3), as khc refuses it.
    if (chunked && has_length) {
        return EBISU_HTTP_ERR_INVALID_RESPONSE;
    }

    out->status = status >= 200 ? status : 0;
    if (!r->handler->on_response(status, r->handler->userdata)) {
        return EBISU_HTTP_ERR_HEADER_CALLBACK;
    }
    for (const char* line = line_end + 2; line < end; ) {
        const char* next = strstr(line, "\r\n");
        const size_t line_length = next != NULL ? (size_t)(next - line) : (size_t)(end - line);
        if (line_length == 0) {
            break;
        }
        if (!r->handler->on_header(line, line_length, r->handler->userdata)) {
            return EBISU_HTTP_ERR_HEADER_CALLBACK;
        }
        line = next != NULL ? next + 2 : end;
    }
    // A HEAD request, a 204 or a 304 has no body, whatever its Content-Length.
    *out_has_length = has_length && status != 204 && status != 304 &&
        strcmp(r->request->method, "HEAD") != 0;
    *out_content_length = content_length;
    return EBISU_HTTP_OK;
}

/* Hands over the interim responses WinHTTP said came, in order. */
static ebisu_http_code_t _hand_over_interim(_request_t* r)
{
    const LONG count = InterlockedCompareExchange(&r->interim_count, 0, 0);
    for (LONG i = 0; i < count; ++i) {
        if (r->interim[i] < 100) {
            return EBISU_HTTP_ERR_INVALID_RESPONSE;
        }
        if (!r->handler->on_response(r->interim[i], r->handler->userdata)) {
            return EBISU_HTTP_ERR_HEADER_CALLBACK;
        }
    }
    if (InterlockedCompareExchange(&r->interim_lost, 0, 0) != 0) {
        return EBISU_HTTP_ERR_INVALID_RESPONSE;
    }
    return EBISU_HTTP_OK;
}

/* Writes data whole, in the time left. */
static ebisu_http_code_t _write(_request_t* r, const char* data, size_t length,
        ebisu_http_response_t* out)
{
    while (length > 0) {
        if (!_bound_step(r)) {
            return EBISU_HTTP_ERR_TIMEOUT;
        }
        DWORD written = 0;
        if (!WinHttpWriteData(r->handle, data, (DWORD)length, &written)) {
            return _code(r, GetLastError(), STEP_SENDING, out);
        }
        if (written == 0) {
            out->sock_error = EBISU_SOCK_ERROR_CLOSED;
            return EBISU_HTTP_ERR_SEND;
        }
        data += written;
        length -= written;
    }
    return EBISU_HTTP_OK;
}

/* Sends the body read_body gives: as it is, of a length known, or chunked,
 * each part framed as a chunk and a last one of 0 after them. */
static ebisu_http_code_t _send_body(_request_t* r, char* buffer, ebisu_http_response_t* out)
{
    const ebisu_http_handler_t* handler = r->handler;
    const size_t body_length = r->request->body_length;
    if (body_length != EBISU_HTTP_BODY_LENGTH_UNKNOWN) {
        size_t given = 0;
        while (given < body_length) {
            const size_t room = body_length - given < BUFFER_SIZE ? body_length - given : BUFFER_SIZE;
            size_t length = 0;
            if (!handler->read_body(buffer, room, &length, handler->userdata) ||
                    length > room || length == 0) {
                // Less than the body is, or more: WinHTTP has sent its length.
                return EBISU_HTTP_ERR_READ_CALLBACK;
            }
            const ebisu_http_code_t res = _write(r, buffer, length, out);
            if (res != EBISU_HTTP_OK) {
                return res;
            }
            given += length;
        }
        return EBISU_HTTP_OK;
    }
    const size_t room = BUFFER_SIZE - CHUNK_HEAD - CHUNK_TAIL;
    for (;;) {
        size_t length = 0;
        char* data = buffer + CHUNK_HEAD;
        if (!handler->read_body(data, room, &length, handler->userdata) || length > room) {
            return EBISU_HTTP_ERR_READ_CALLBACK;
        }
        if (length == 0) {
            return _write(r, "0\r\n\r\n", 5, out);
        }
        // The chunk's size goes right before it.
        char size[CHUNK_HEAD + 1];
        const int size_length = snprintf(size, sizeof(size), "%lx\r\n", (unsigned long)length);
        memcpy(data - size_length, size, (size_t)size_length);
        memcpy(data + length, "\r\n", 2);
        const ebisu_http_code_t res = _write(r, data - size_length,
                (size_t)size_length + length + 2, out);
        if (res != EBISU_HTTP_OK) {
            return res;
        }
    }
}

/* Hands over the final response's body, as WinHTTP reads it without its
 * framing, until it ends. */
static ebisu_http_code_t _receive_body(_request_t* r, char* buffer, bool has_length,
        ULONGLONG content_length, ebisu_http_response_t* out)
{
    ULONGLONG received = 0;
    for (;;) {
        if (!_bound_step(r)) {
            return EBISU_HTTP_ERR_TIMEOUT;
        }
        DWORD available = 0;
        if (!WinHttpQueryDataAvailable(r->handle, &available)) {
            return _code(r, GetLastError(), STEP_RECEIVING, out);
        }
        if (available == 0) {
            break;
        }
        DWORD read = 0;
        if (!WinHttpReadData(r->handle, buffer,
                    available < BUFFER_SIZE ? available : BUFFER_SIZE, &read)) {
            return _code(r, GetLastError(), STEP_RECEIVING, out);
        }
        if (read == 0) {
            break;
        }
        received += read;
        if (!r->handler->on_body(buffer, read, r->handler->userdata)) {
            return EBISU_HTTP_ERR_BODY_CALLBACK;
        }
    }
    // WinHTTP may end a body the connection cut short as if it were whole.
    if (has_length && received < content_length) {
        out->sock_error = EBISU_SOCK_ERROR_CLOSED;
        return EBISU_HTTP_ERR_RECV;
    }
    return EBISU_HTTP_OK;
}

/* Sends the request, and hands over its response. */
static ebisu_http_code_t _exchange(_request_t* r, const WCHAR* headers, DWORD headers_length,
        char* buffer, ebisu_http_response_t* out)
{
    const ebisu_http_request_t* request = r->request;
    const bool with_body = r->handler->read_body != NULL;
    const bool chunked = with_body && request->body_length == EBISU_HTTP_BODY_LENGTH_UNKNOWN;
    if (with_body && !chunked && request->body_length >= (size_t)0xffffffffu) {
        return EBISU_HTTP_ERR_TOO_LARGE_DATA;
    }
    const DWORD total = !with_body || chunked ? 0 : (DWORD)request->body_length;
    // Added before the request is sent, so that WinHTTP knows of
    // Transfer-Encoding by then, and adds no Content-Length.
    if (headers_length > 0 &&
            !WinHttpAddRequestHeaders(r->handle, headers, headers_length, WINHTTP_ADDREQ_FLAG_ADD)) {
        return _code(r, GetLastError(), STEP_CONNECTING, out);
    }
    if (!_bound_step(r)) {
        return EBISU_HTTP_ERR_TIMEOUT;
    }
    if (!WinHttpSendRequest(r->handle, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA,
                0, chunked ? WINHTTP_IGNORE_REQUEST_TOTAL_LENGTH : total, (DWORD_PTR)r)) {
        return _code(r, GetLastError(), STEP_CONNECTING, out);
    }
    if (with_body) {
        const ebisu_http_code_t res = _send_body(r, buffer, out);
        if (res != EBISU_HTTP_OK) {
            return res;
        }
    }
    if (!_bound_step(r)) {
        return EBISU_HTTP_ERR_TIMEOUT;
    }
    const BOOL received = WinHttpReceiveResponse(r->handle, NULL);
    const DWORD error = received ? ERROR_SUCCESS : GetLastError();
    // What came before the final response, or before the failure.
    ebisu_http_code_t res = _hand_over_interim(r);
    if (res != EBISU_HTTP_OK) {
        return res;
    }
    if (!received) {
        return _code(r, error, STEP_RECEIVING, out);
    }

    char* head = NULL;
    size_t head_length = 0;
    res = _raw_head(r, STEP_RECEIVING, out, &head, &head_length);
    if (res != EBISU_HTTP_OK) {
        return res;
    }
    bool has_length = false;
    ULONGLONG content_length = 0;
    res = _hand_over_head(r, head, head_length, out, &has_length, &content_length);
    free(head);
    if (res != EBISU_HTTP_OK) {
        return res;
    }
    // WinHTTP's final response is never an interim one, but a 101 would be.
    if (out->status == 0) {
        return EBISU_HTTP_ERR_INVALID_RESPONSE;
    }
    return _receive_body(r, buffer, has_length, content_length, out);
}

static ebisu_http_code_t _perform(
        ebisu_http_t* self,
        const ebisu_http_request_t* request,
        const ebisu_http_handler_t* handler,
        ebisu_http_response_t* out_response)
{
    ebisu_winhttp_http_t* http = EBISU_CONTAINER_OF(self, ebisu_winhttp_http_t, base);
    out_response->status = 0;
    out_response->header_skipped = false;
    out_response->sock_error = EBISU_SOCK_ERROR_NONE;
    out_response->sock_error_detail = 0;
    if (http->_session == NULL || request->method == NULL || request->host == NULL ||
            request->path == NULL || handler->on_response == NULL ||
            handler->on_header == NULL || handler->on_body == NULL ||
            (request->headers == NULL && request->headers_length > 0)) {
        return EBISU_HTTP_ERR_FAIL;
    }
    const size_t headers_length = request->headers != NULL ? request->headers_length : 0;
    // WinHTTP sends a backslash in the path as a slash.
    if (!_is_request_text(request->method) || !_is_request_text(request->host) ||
            request->path[0] != '/' || !_is_request_text(request->path) ||
            strchr(request->path, '\\') != NULL ||
            !_are_headers(request->headers, headers_length)) {
        return EBISU_HTTP_ERR_FAIL;
    }

    _request_t r;
    memset(&r, 0, sizeof(r));
    r.request = request;
    r.handler = handler;
    if (request->timeout_ms > 0) {
        r.deadline = GetTickCount64() + request->timeout_ms;
    }
    const bool chunked = handler->read_body != NULL &&
        request->body_length == EBISU_HTTP_BODY_LENGTH_UNKNOWN;
    static const char chunked_header[] = "Transfer-Encoding: chunked\r\n";
    const size_t chunked_length = chunked ? sizeof(chunked_header) - 1 : 0;

    WCHAR* method = _widen(request->method, strlen(request->method), 0);
    // An IPv6 address goes in brackets, as WinHttpConnect() takes it.
    const bool literal = strchr(request->host, ':') != NULL;
    const size_t host_length = strlen(request->host);
    WCHAR* host = _widen(request->host, host_length, literal ? 2 : 0);
    WCHAR* path = _widen(request->path, strlen(request->path), 0);
    WCHAR* headers = _widen(request->headers != NULL ? request->headers : "", headers_length,
            chunked_length);
    char* buffer = malloc(BUFFER_SIZE);
    HINTERNET connection = NULL;
    ebisu_http_code_t res = EBISU_HTTP_OK;
    if (method == NULL || host == NULL || path == NULL || headers == NULL || buffer == NULL) {
        res = EBISU_HTTP_ERR_ALLOCATION;
        goto end;
    }
    for (size_t i = 0; i < chunked_length; ++i) {
        headers[headers_length + i] = (WCHAR)chunked_header[i];
    }
    headers[headers_length + chunked_length] = 0;
    if (literal) {
        memmove(host + 1, host, host_length * sizeof(WCHAR));
        host[0] = L'[';
        host[host_length + 1] = L']';
        host[host_length + 2] = 0;
    }

    connection = WinHttpConnect(http->_session, host,
            request->port != 0 ? request->port : INTERNET_DEFAULT_PORT, 0);
    if (connection == NULL) {
        res = _code(&r, GetLastError(), STEP_CONNECTING, out_response);
        goto end;
    }
    // The path is sent as it is given, percent-encoded already.
    r.handle = WinHttpOpenRequest(connection, method, path, NULL, WINHTTP_NO_REFERER,
            WINHTTP_DEFAULT_ACCEPT_TYPES,
            (request->tls ? WINHTTP_FLAG_SECURE : 0) | WINHTTP_FLAG_ESCAPE_DISABLE |
            WINHTTP_FLAG_ESCAPE_DISABLE_QUERY);
    if (r.handle == NULL) {
        res = _code(&r, GetLastError(), STEP_CONNECTING, out_response);
        goto end;
    }
    // A redirect is a response like any other, as the body is given once, and
    // so are a challenge to authenticate and a cookie.
    DWORD features = WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION |
        WINHTTP_DISABLE_REDIRECTS;
    DWORD_PTR context = (DWORD_PTR)&r;
    if (!WinHttpSetOption(r.handle, WINHTTP_OPTION_DISABLE_FEATURE, &features,
                sizeof(features)) ||
            !WinHttpSetOption(r.handle, WINHTTP_OPTION_CONTEXT_VALUE, &context,
                sizeof(context))) {
        res = _code(&r, GetLastError(), STEP_CONNECTING, out_response);
        goto end;
    }
    if (WinHttpSetStatusCallback(r.handle, _on_status,
                WINHTTP_CALLBACK_FLAG_INTERMEDIATE_RESPONSE | WINHTTP_CALLBACK_FLAG_SECURE_FAILURE,
                0) == WINHTTP_INVALID_STATUS_CALLBACK) {
        res = _code(&r, GetLastError(), STEP_CONNECTING, out_response);
        goto end;
    }
    for (size_t i = 0; i < sizeof(_timeout_options) / sizeof(_timeout_options[0]); ++i) {
        DWORD size = sizeof(r.timeouts[i]);
        if (!WinHttpQueryOption(r.handle, _timeout_options[i], &r.timeouts[i], &size) ||
                r.timeouts[i] == (DWORD)-1) {
            r.timeouts[i] = 0;
        }
    }

    res = _exchange(&r, headers, (DWORD)(headers_length + chunked_length), buffer, out_response);

end:
    if (r.handle != NULL) {
        WinHttpSetStatusCallback(r.handle, NULL, 0, 0);
        WinHttpCloseHandle(r.handle);
    }
    if (connection != NULL) {
        WinHttpCloseHandle(connection);
    }
    free(buffer);
    free(headers);
    free(path);
    free(host);
    free(method);
    return res;
}

static const ebisu_http_ops_t _ops = { _perform };

void ebisu_winhttp_http_init(ebisu_winhttp_http_t* http, HINTERNET session)
{
    http->base.ops = &_ops;
    http->_session = session;
}
/* vim:set ts=4 sts=4 sw=4 et fenc=UTF-8 ff=unix: */
