#ifndef KII_IMPL_H
#define KII_IMPL_H

#include "kii.h"

/* What a kii_code_t the HTTP client's ending of a request is. */
kii_code_t _convert_code(ebisu_http_code_t code);

#ifdef EBISU_NO_LOG
/* Built without logging, nothing is logged, and the arguments aren't
   evaluated. */
#define _kii_log(kii, level, ...) ((void)0)
#else
/* Logs a message with the logger set by kii_set_logger(), if any. */
#define _kii_log(kii, level, ...) ebisu_log((kii)->_logger, (level), __VA_ARGS__)
#endif

void _reset_buff(kii_t* kii);

/* Whether a field jkii_parse() was to copy was too long for where it goes, a
 * token for its array in kii_author_t: logged, with the size and the name of
 * what sets it, as nothing else says why the token wasn't taken. */
bool _kii_field_too_long(kii_t* kii, const jkii_field_t* field, const char* what,
        const char* size_name);
/* Whether a string field jkii found, without copying it, fits a buffer of size
 * bytes: for a response read through once before anything of it is kept, so
 * that one that can't be read whole changes nothing. Logged if it doesn't. */
bool _kii_field_fits(kii_t* kii, const jkii_field_t* field, size_t size, const char* what,
        const char* size_name);

/* Readies the kii_t for a call's request: no method, host or path yet, a
 * body of unknown length, and no response. The headers of a call before are
 * freed, and the body is read from kii's buffer again. */
void _kii_req_reset(kii_t* kii);

/* Sets the request's method, which is copied, its host, which has to last as
 * long as the call, or its path, which is copied: KII_ERR_TOO_LARGE_DATA for
 * one that doesn't fit kii_req_t, or for a host, KII_APP_HOST_MAX_SIZE, and
 * KII_ERR_FAIL for one with a space or a control character, which would break
 * the request line or the Host header. The request is left as it was then. */
kii_code_t _kii_req_set_method(kii_t* kii, const char* method);
kii_code_t _kii_req_set_host(kii_t* kii, const char* host);
kii_code_t _kii_req_set_path(kii_t* kii, const char* path);

/* The body's length, or EBISU_HTTP_BODY_LENGTH_UNKNOWN to send it chunked. */
void _kii_req_set_body_length(kii_t* kii, size_t length);

/* What gives the request's body, and what takes the response's. */
void _kii_req_set_reader(kii_t* kii, KII_CB_READ read, void* userdata);
void _kii_resp_set_writer(kii_t* kii, KII_CB_WRITE write, void* userdata);

/* Forgets the last response: its status, a header skipped, why the
 * connection failed, and its date. */
void _kii_resp_clear(kii_t* kii);

/* Sends the request through the HTTP client set by kii_set_http(), and keeps
 * what the client says of it. EBISU_HTTP_ERR_FAIL, sending nothing, without a
 * client. _kii_perform() calls it, with the session's renewals around it. */
ebisu_http_code_t _kii_http_perform(kii_t* kii);

/* Whether an HTTP client is set, with an operation to perform requests: what
 * a task checks before it starts, rather than fail every request. What the
 * client needs of its own, such as khc's socket, is the client's to check. */
bool _kii_http_can_run(const kii_t* kii);

/* Has the request's body read from kii's buffer, as it is unless
 * kii_api_call_set_body_reader() gave a reader. */
void _body_from_buff(kii_t* kii);

/* Readies the request's header buffer for its first header: the one
 * kii_set_req_header_buff() gave, or one of KII_REQ_HEADER_BUFF_SIZE bytes
 * allocated for the request. KII_ERR_ALLOCATION if it can't be. */
kii_code_t _req_headers_open(kii_t* kii);

/* Clears the request's headers, and frees the buffer allocated for them. */
void _req_headers_free_all(kii_t* kii);

/* Clears the buffer set by kii_set_buff(), as kii->_rw_buff points at it,
 * after a request whose body or response held a secret: a password, a token
 * or MQTT credentials. A response whose status refused the request is kept,
 * as it says why and holds none. The HTTP client clears what it held of the
 * request, as khc clears its stream buffer once a request ends. */
void _kii_clear_buffers(kii_t* kii);

/* Gives the clock set with kii_set_clock(), if any, the date of the response
 * just read. */
void _kii_clock_record(kii_t* kii);

int _parse_etag(const char* header, size_t header_len, char* buff, size_t buff_len);

/* Forgets what the last response's headers said: its ETag and whether one
 * was lost, whether its Content-Type is Kii's for an error, its X-Step-Count
 * and its X-Environment-Version. */
void _kii_clear_resp_headers(kii_t* kii);

/* The same but for the ETag and whether one was lost, which stay until the
 * next response starts: see _http_on_response(). */
void _kii_clear_resp_headers_but_etag(kii_t* kii);

/* Reads what kii keeps of one response header, as the HTTP client gives it,
 * "Name: value" without its CRLF. */
void _kii_read_resp_header(kii_t* kii, const char* header, size_t header_len);

/* Whether the last response may have had an ETag kii_get_etag() doesn't give:
   one too long for kii's buffer, or a header too long for the HTTP client,
   which it skipped, with no ETag read. */
bool _kii_etag_unknown(kii_t* kii);

/* Appends to the request body being built in the buffer, of length len so far:
 * before, value escaped for a JSON string, and after. Returns the new length,
 * or -1 if that doesn't fit, or if len is -1 already, so that calls can be
 * chained and checked once. */
int _kii_body_append(
        kii_t* kii,
        int len,
        const char* before,
        const char* value,
        const char* after);

extern const char _APP_KEY_HEADER[];
extern const char _CONTENT_LENGTH_ZERO[];

size_t _cb_read_buff(char *buffer, size_t size, void *userdata);
size_t _cb_write_buff(char *buffer, size_t size, void *userdata);

#endif
