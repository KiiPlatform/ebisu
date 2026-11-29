/* khc as an ebisu_http_t: each request performed through khc_t's base is set
 * on khc and performed with khc_perform(), with callbacks that call the
 * handler's. */
#include "khc.h"
#include "khc_impl.h"

#include <ebisu_object.h>

/* A read callback fails khc_perform() by giving more than it was asked for. */
static size_t _read_body(char* buffer, size_t size, void* userdata)
{
    khc_t* khc = (khc_t*)userdata;
    const ebisu_http_handler_t* handler = khc->_handler;
    size_t length = 0;
    if (!handler->read_body(buffer, size, &length, handler->userdata) || length > size) {
        return size + 1;
    }
    return length;
}

/* khc gives each response's status line first, which it has read the status
 * code from already: that is the response starting. The lines after it are
 * its headers. */
static size_t _header(char* buffer, size_t size, void* userdata)
{
    khc_t* khc = (khc_t*)userdata;
    const ebisu_http_handler_t* handler = khc->_handler;
    bool taken = khc->_resp_status_line_given ?
        handler->on_header(buffer, size, handler->userdata) :
        handler->on_response(khc->_status_code, handler->userdata);
    return taken ? size : 0;
}

static size_t _body(char* buffer, size_t size, void* userdata)
{
    khc_t* khc = (khc_t*)userdata;
    const ebisu_http_handler_t* handler = khc->_handler;
    return handler->on_body(buffer, size, handler->userdata) ? size : 0;
}

ebisu_http_code_t _khc_http_code(khc_code_t code)
{
    switch (code) {
        case KHC_ERR_OK:
            return EBISU_HTTP_OK;
        case KHC_ERR_SOCK_CONNECT:
            return EBISU_HTTP_ERR_CONNECT;
        case KHC_ERR_SOCK_SEND:
            return EBISU_HTTP_ERR_SEND;
        case KHC_ERR_SOCK_RECV:
            return EBISU_HTTP_ERR_RECV;
        case KHC_ERR_HEADER_CALLBACK:
            return EBISU_HTTP_ERR_HEADER_CALLBACK;
        case KHC_ERR_WRITE_CALLBACK:
            return EBISU_HTTP_ERR_BODY_CALLBACK;
        case KHC_ERR_ALLOCATION:
            return EBISU_HTTP_ERR_ALLOCATION;
        case KHC_ERR_TOO_LARGE_DATA:
            return EBISU_HTTP_ERR_TOO_LARGE_DATA;
        case KHC_ERR_READ_CALLBACK:
            return EBISU_HTTP_ERR_READ_CALLBACK;
        case KHC_ERR_TIMEOUT:
            return EBISU_HTTP_ERR_TIMEOUT;
        case KHC_ERR_CANCELLED:
            return EBISU_HTTP_ERR_CANCELLED;
        case KHC_ERR_INVALID_RESPONSE:
            return EBISU_HTTP_ERR_INVALID_RESPONSE;
        // No longer returned: closing doesn't change the result.
        case KHC_ERR_SOCK_CLOSE:
        case KHC_ERR_FAIL:
            break;
    }
    return EBISU_HTTP_ERR_FAIL;
}

static ebisu_http_code_t _perform(
        ebisu_http_t* self,
        const ebisu_http_request_t* request,
        const ebisu_http_handler_t* handler,
        ebisu_http_response_t* out_response)
{
    khc_t* khc = EBISU_CONTAINER_OF(self, khc_t, base);
    out_response->status = 0;
    out_response->header_skipped = false;
    out_response->sock_error = EBISU_SOCK_ERROR_NONE;
    out_response->sock_error_detail = 0;
    if (request->method == NULL || request->host == NULL || request->path == NULL ||
            handler->on_response == NULL || handler->on_header == NULL ||
            handler->on_body == NULL) {
        return EBISU_HTTP_ERR_FAIL;
    }
    khc_code_t code = khc_set_method(khc, request->method);
    if (code == KHC_ERR_OK) {
        code = khc_set_host(khc, request->host);
    }
    if (code == KHC_ERR_OK) {
        code = khc_set_path(khc, request->path);
    }
    if (code != KHC_ERR_OK) {
        return _khc_http_code(code);
    }
    khc_set_req_headers(khc, request->headers, request->headers_length);
    khc_set_port(khc, request->port);
    khc_enable_insecure(khc, !request->tls);
    khc_set_timeout_ms(khc, request->timeout_ms);
    if (handler->read_body != NULL) {
        khc_set_cb_read(khc, _read_body, khc);
        khc_set_req_body_length(khc, request->body_length);
    } else {
        khc_set_cb_read(khc, NULL, NULL);
        khc_set_req_body_length(khc, KHC_REQ_BODY_LENGTH_UNKNOWN);
    }
    khc_set_cb_header(khc, _header, khc);
    khc_set_cb_write(khc, _body, khc);

    khc->_handler = handler;
    code = khc_perform(khc);
    khc->_handler = NULL;

    // The final response's, or 0 if none came: an interim one is none.
    const uint16_t status = khc_get_status_code(khc);
    out_response->status = status >= 200 ? status : 0;
    out_response->header_skipped = khc_get_resp_header_skipped(khc);
    out_response->sock_error = khc_get_sock_error(khc, &out_response->sock_error_detail);
    return _khc_http_code(code);
}

const ebisu_http_ops_t _khc_http_ops = { _perform };
