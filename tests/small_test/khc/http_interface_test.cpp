#include "catch_amalgamated.hpp"
#include <khc.h>
#include "khc_impl.h"
#include "test_http_script.h"

#include <string>
#include <utility>
#include <vector>

// khc as an ebisu_http_t: each request performed through khc_t's base is sent
// as ebisu_http_request_t says, and its response handed to the
// ebisu_http_handler_t's callbacks.

namespace {

struct Exchange {
    khc_t http;
    test_http_script::HttpScript script;
    ebisu_http_request_t request;
    ebisu_http_handler_t handler;
    ebisu_http_response_t response;

    // What the callbacks were given, in order, and what they return.
    std::string body;
    size_t body_read = 0;
    std::vector<uint16_t> statuses;
    std::vector<std::string> headers;
    std::string received;
    bool read_ok = true;
    bool response_ok = true;
    bool header_ok = true;
    bool body_ok = true;

    Exchange() {
        khc_init(&http);
        script.attach(&http);
        request.method = "POST";
        request.host = "api.example.com";
        request.path = "/x?y=1";
        request.tls = true;
        request.port = 0;
        request.headers = NULL;
        request.headers_length = 0;
        request.body_length = EBISU_HTTP_BODY_LENGTH_UNKNOWN;
        request.timeout_ms = 0;
        handler.read_body = [](char* buffer, size_t size, size_t* out_length, void* userdata) {
            Exchange* e = (Exchange*)userdata;
            size_t n = e->body.size() - e->body_read;
            if (n > size) {
                n = size;
            }
            memcpy(buffer, e->body.data() + e->body_read, n);
            e->body_read += n;
            *out_length = n;
            return e->read_ok;
        };
        handler.on_response = [](uint16_t status, void* userdata) {
            Exchange* e = (Exchange*)userdata;
            e->statuses.push_back(status);
            return e->response_ok;
        };
        handler.on_header = [](const char* field, size_t length, void* userdata) {
            Exchange* e = (Exchange*)userdata;
            e->headers.push_back(std::string(field, length));
            return e->header_ok;
        };
        handler.on_body = [](const char* data, size_t length, void* userdata) {
            Exchange* e = (Exchange*)userdata;
            e->received.append(data, length);
            return e->body_ok;
        };
        handler.userdata = this;
        response.status = 1;
        response.header_skipped = true;
        response.sock_error = EBISU_SOCK_ERROR_OTHER;
        response.sock_error_detail = 1;
    }

    ebisu_http_code_t perform() {
        return http.base.ops->perform(&http.base, &request, &handler, &response);
    }

    const std::string& sent() const {
        return script.requests.back();
    }
};

const std::string OK = "HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\nContent-Length: 2\r\n\r\nok";

}

TEST_CASE( "khc sends the request an ebisu_http_t is given" ) {
    Exchange e;
    e.script.responses = { OK };
    e.request.headers = "Accept: text/plain\r\nX-Id: 7\r\n";
    e.request.headers_length = strlen(e.request.headers);
    uint16_t port = 0;
    std::string host;
    auto connect = e.script.ctx.on_connect;
    e.script.ctx.on_connect = [&](void* ctx, const char* h, uint16_t p) {
        host = h;
        port = p;
        return connect(ctx, h, p);
    };

    SECTION("with a body of known length") {
        e.body = "{\"k\":1}";
        e.request.body_length = e.body.size();
        CHECK( e.perform() == EBISU_HTTP_OK );
        CHECK( e.sent().find("POST /x?y=1 HTTP/1.1\r\n") == 0 );
        CHECK( test_http_script::contains(e.sent(), "Accept: text/plain\r\nX-Id: 7\r\n") );
        CHECK( test_http_script::contains(e.sent(), "Content-Length: 7\r\n") );
        CHECK( !test_http_script::contains(e.sent(), "Transfer-Encoding") );
        CHECK( e.sent().substr(e.sent().size() - 7) == "{\"k\":1}" );
        CHECK( host == "api.example.com" );
        CHECK( port == 443 );
    }

    SECTION("with one of unknown length, chunked") {
        e.body = "abc";
        CHECK( e.perform() == EBISU_HTTP_OK );
        CHECK( test_http_script::contains(e.sent(), "Transfer-Encoding: chunked\r\n") );
        CHECK( test_http_script::contains(e.sent(), "\r\n\r\n3\r\nabc\r\n0\r\n\r\n") );
    }

    SECTION("without a body, for a method that may have one") {
        e.handler.read_body = NULL;
        CHECK( e.perform() == EBISU_HTTP_OK );
        CHECK( e.sent().find("POST /x?y=1 HTTP/1.1\r\n") == 0 );
        CHECK( test_http_script::contains(e.sent(), "Content-Length: 0\r\n") );
        CHECK( !test_http_script::contains(e.sent(), "Transfer-Encoding") );
    }

    SECTION("without a body, and in plain HTTP") {
        e.request.method = "GET";
        e.handler.read_body = NULL;
        e.request.tls = false;
        CHECK( e.perform() == EBISU_HTTP_OK );
        CHECK( e.sent().find("GET /x?y=1 HTTP/1.1\r\n") == 0 );
        CHECK( !test_http_script::contains(e.sent(), "Transfer-Encoding") );
        CHECK( port == 80 );
    }

    SECTION("each time as that request says, whatever came before") {
        e.script.responses = { OK, OK };
        e.body = "abc";
        e.request.body_length = 3;
        REQUIRE( e.perform() == EBISU_HTTP_OK );
        e.request.method = "DELETE";
        e.request.path = "/z";
        e.request.headers = NULL;
        e.request.headers_length = 0;
        e.handler.read_body = NULL;
        REQUIRE( e.perform() == EBISU_HTTP_OK );
        CHECK( e.sent().find("DELETE /z HTTP/1.1\r\n") == 0 );
        CHECK( !test_http_script::contains(e.sent(), "X-Id") );
        CHECK( !test_http_script::contains(e.sent(), "Content-Length: 3") );
    }
}

TEST_CASE( "khc connects to the port an ebisu_http_t's request says" ) {
    Exchange e;
    e.script.responses = { OK };
    e.handler.read_body = NULL;
    e.request.method = "GET";
    uint16_t port = 0;
    auto connect = e.script.ctx.on_connect;
    e.script.ctx.on_connect = [&](void* ctx, const char* h, uint16_t p) {
        port = p;
        return connect(ctx, h, p);
    };

    SECTION("another than the scheme's, after the host in Host") {
        e.request.port = 8443;
        CHECK( e.perform() == EBISU_HTTP_OK );
        CHECK( port == 8443 );
        CHECK( test_http_script::contains(e.sent(), "\r\nHOST: api.example.com:8443\r\n") );
    }

    SECTION("the scheme's own, named or not, left out of Host") {
        SECTION("TLS's") {
            e.request.port = 443;
        }
        SECTION("plain HTTP's") {
            e.request.tls = false;
            e.request.port = 80;
        }
        SECTION("none") {
            e.request.port = 0;
        }
        CHECK( e.perform() == EBISU_HTTP_OK );
        CHECK( port == (e.request.tls ? 443 : 80) );
        CHECK( test_http_script::contains(e.sent(), "\r\nHOST: api.example.com\r\n") );
    }

    SECTION("TLS's own in plain HTTP is another") {
        e.request.tls = false;
        e.request.port = 443;
        CHECK( e.perform() == EBISU_HTTP_OK );
        CHECK( port == 443 );
        CHECK( test_http_script::contains(e.sent(), "\r\nHOST: api.example.com:443\r\n") );
    }

    SECTION("and in the URL of an absolute target") {
        khc_enable_absolute_target(&e.http, true);
        e.request.tls = false;
        e.request.port = 8080;
        CHECK( e.perform() == EBISU_HTTP_OK );
        CHECK( e.sent().find("GET http://api.example.com:8080/x?y=1 HTTP/1.1\r\n") == 0 );
    }

    SECTION("each request its own") {
        e.script.responses = { OK, OK };
        e.request.port = 65535;
        REQUIRE( e.perform() == EBISU_HTTP_OK );
        CHECK( test_http_script::contains(e.sent(), "\r\nHOST: api.example.com:65535\r\n") );
        e.request.port = 0;
        REQUIRE( e.perform() == EBISU_HTTP_OK );
        CHECK( port == 443 );
        CHECK( test_http_script::contains(e.sent(), "\r\nHOST: api.example.com\r\n") );
    }
}

TEST_CASE( "khc hands an ebisu_http_t's handler each response, its headers and its body" ) {
    Exchange e;

    SECTION("the status of each response first, not its status line") {
        e.script.responses = { "HTTP/1.1 100 Continue\r\n\r\n"
            "HTTP/1.1 201 Created\r\nETag: \"1\"\r\nContent-Length: 2\r\n\r\n{}" };
        CHECK( e.perform() == EBISU_HTTP_OK );
        CHECK( e.statuses == std::vector<uint16_t>{ 100, 201 } );
        CHECK( e.headers == std::vector<std::string>{ "ETag: \"1\"", "Content-Length: 2" } );
        CHECK( e.received == "{}" );
        CHECK( e.response.status == 201 );
        CHECK( e.response.header_skipped == false );
        CHECK( e.response.sock_error == EBISU_SOCK_ERROR_NONE );
        CHECK( e.response.sock_error_detail == 0 );
    }

    // ebisu_http.h has a status from 100 to 999.
    SECTION("a status below 100 is no response") {
        e.script.responses = { "HTTP/1.1 099 OK\r\nContent-Length: 0\r\n\r\n" };
        CHECK( e.perform() == EBISU_HTTP_ERR_INVALID_RESPONSE );
        CHECK( e.statuses.empty() );
        CHECK( e.headers.empty() );
        CHECK( e.response.status == 0 );
    }

    // The status is the final response's, or 0 if none came.
    SECTION("an interim response the connection closed after is no final one") {
        e.script.responses = { "HTTP/1.1 100 Continue\r\n\r\n" };
        CHECK( e.perform() == EBISU_HTTP_ERR_RECV );
        CHECK( e.statuses == std::vector<uint16_t>{ 100 } );
        CHECK( e.response.status == 0 );
    }

    SECTION("a header too long for khc's buffer is skipped, and said so") {
        char header_buff[32];
        khc_set_resp_header_buff(&e.http, header_buff, sizeof(header_buff));
        e.script.responses = { "HTTP/1.1 200 OK\r\nX-Long: " + std::string(64, 'x') +
            "\r\nContent-Length: 0\r\n\r\n" };
        CHECK( e.perform() == EBISU_HTTP_OK );
        CHECK( e.headers == std::vector<std::string>{ "Content-Length: 0" } );
        CHECK( e.response.header_skipped == true );
        CHECK( e.received.empty() );
    }

    SECTION("a callback that refuses stops the request") {
        e.script.responses = { OK };
        SECTION("the body's reader") {
            e.body = "abc";
            e.read_ok = false;
            CHECK( e.perform() == EBISU_HTTP_ERR_READ_CALLBACK );
        }
        SECTION("the response's start") {
            e.response_ok = false;
            CHECK( e.perform() == EBISU_HTTP_ERR_HEADER_CALLBACK );
            CHECK( e.headers.empty() );
        }
        SECTION("a header") {
            e.header_ok = false;
            CHECK( e.perform() == EBISU_HTTP_ERR_HEADER_CALLBACK );
            CHECK( e.headers.size() == 1 );
        }
        SECTION("the body") {
            e.body_ok = false;
            CHECK( e.perform() == EBISU_HTTP_ERR_BODY_CALLBACK );
            CHECK( e.response.status == 200 );
        }
    }

    SECTION("a reader that gives more than it was asked for fails the request") {
        e.script.responses = { OK };
        e.handler.read_body = [](char*, size_t size, size_t* out_length, void*) {
            *out_length = size + 1;
            return true;
        };
        CHECK( e.perform() == EBISU_HTTP_ERR_READ_CALLBACK );
    }
}

TEST_CASE( "khc says how a request performed through it ended" ) {
    Exchange e;

    SECTION("not connected, and why, as the socket says") {
        e.script.ctx.on_last_error = [](long* out_detail) {
            *out_detail = -2;
            return EBISU_SOCK_ERROR_DNS;
        };
        // No response for the connection, which refuses it.
        CHECK( e.perform() == EBISU_HTTP_ERR_CONNECT );
        CHECK( e.response.status == 0 );
        CHECK( e.response.sock_error == EBISU_SOCK_ERROR_DNS );
        CHECK( e.response.sock_error_detail == -2 );
    }

    SECTION("sending failed") {
        e.script.responses = { OK };
        e.script.ctx.on_send = [](void*, const char*, size_t, size_t*) { return EBISU_SOCK_FAIL; };
        CHECK( e.perform() == EBISU_HTTP_ERR_SEND );
    }

    SECTION("the connection closed before the response ended") {
        e.script.responses = { "HTTP/1.1 200 OK\r\nContent-Length: 10\r\n\r\nshort" };
        CHECK( e.perform() == EBISU_HTTP_ERR_RECV );
        CHECK( e.response.status == 200 );
        CHECK( e.response.sock_error == EBISU_SOCK_ERROR_CLOSED );
    }

    SECTION("a response khc can't read") {
        e.script.responses = { "SMTP ready\r\n\r\n" };
        CHECK( e.perform() == EBISU_HTTP_ERR_INVALID_RESPONSE );
    }

    SECTION("too long, as the request's timeout allows") {
        e.script.responses = { OK };
        uint64_t now = 0;
        test_callbacks::SystemCtx sys;
        sys.on_monotonic_ms = [&now]() { return now; };
        sys.on_delay_ms = [&now](uint32_t ms) { now += ms; };
        khc_set_system(&e.http, sys.system());
        auto recv = e.script.ctx.on_recv;
        e.script.ctx.on_recv = [&now, recv](void* ctx, char* buffer, size_t, size_t* out) {
            now += 100;
            return recv(ctx, buffer, 1, out);
        };
        e.request.timeout_ms = 1000;
        CHECK( e.perform() == EBISU_HTTP_ERR_TIMEOUT );
        // And no longer once a request without one comes.
        e.script.responses.push_back(OK);
        e.request.timeout_ms = 0;
        CHECK( e.perform() == EBISU_HTTP_OK );
    }

    SECTION("cancelled, by khc's own callback") {
        e.script.responses = { OK };
        khc_set_cb_continue(&e.http, [](void*) { return false; }, NULL);
        CHECK( e.perform() == EBISU_HTTP_ERR_CANCELLED );
    }

    SECTION("a request khc can't send, sending nothing") {
        e.script.responses = { OK };
        SECTION("a path with a space") {
            e.request.path = "/a b";
            CHECK( e.perform() == EBISU_HTTP_ERR_FAIL );
        }
        SECTION("a method too long for khc") {
            const std::string method(KHC_METHOD_MAX_SIZE, 'M');
            e.request.method = method.c_str();
            CHECK( e.perform() == EBISU_HTTP_ERR_TOO_LARGE_DATA );
        }
        SECTION("a host with a control character") {
            e.request.host = "api\r.example.com";
            CHECK( e.perform() == EBISU_HTTP_ERR_FAIL );
        }
        SECTION("headers that aren't lines") {
            e.request.headers = "X-Id: 7";
            e.request.headers_length = strlen(e.request.headers);
            CHECK( e.perform() == EBISU_HTTP_ERR_FAIL );
        }
        SECTION("no host") {
            e.request.host = NULL;
            CHECK( e.perform() == EBISU_HTTP_ERR_FAIL );
        }
        SECTION("no header callback") {
            e.handler.on_header = NULL;
            CHECK( e.perform() == EBISU_HTTP_ERR_FAIL );
        }
        CHECK( e.script.requests.empty() );
        CHECK( e.response.status == 0 );
        CHECK( e.response.header_skipped == false );
        CHECK( e.response.sock_error == EBISU_SOCK_ERROR_NONE );
    }
}

TEST_CASE( "khc keeps its own settings across the requests performed through it" ) {
    Exchange e;
    e.script.responses = { OK, OK };
    khc_enable_absolute_target(&e.http, true);
    e.request.tls = false;
    REQUIRE( e.perform() == EBISU_HTTP_OK );
    REQUIRE( e.perform() == EBISU_HTTP_OK );
    CHECK( e.sent().find("POST http://api.example.com/x?y=1 HTTP/1.1\r\n") == 0 );
}
// Each of khc's codes, as a request performed through base ends with it. Some
// a test can't bring about through a scripted socket, such as a failed
// allocation, so they are checked here one by one.
TEST_CASE( "Each khc_code_t is an ebisu_http_code_t" ) {
    const std::pair<khc_code_t, ebisu_http_code_t> codes[] = {
        { KHC_ERR_OK, EBISU_HTTP_OK },
        { KHC_ERR_SOCK_CONNECT, EBISU_HTTP_ERR_CONNECT },
        { KHC_ERR_SOCK_CLOSE, EBISU_HTTP_ERR_FAIL },
        { KHC_ERR_SOCK_SEND, EBISU_HTTP_ERR_SEND },
        { KHC_ERR_SOCK_RECV, EBISU_HTTP_ERR_RECV },
        { KHC_ERR_HEADER_CALLBACK, EBISU_HTTP_ERR_HEADER_CALLBACK },
        { KHC_ERR_WRITE_CALLBACK, EBISU_HTTP_ERR_BODY_CALLBACK },
        { KHC_ERR_ALLOCATION, EBISU_HTTP_ERR_ALLOCATION },
        { KHC_ERR_TOO_LARGE_DATA, EBISU_HTTP_ERR_TOO_LARGE_DATA },
        { KHC_ERR_FAIL, EBISU_HTTP_ERR_FAIL },
        { KHC_ERR_READ_CALLBACK, EBISU_HTTP_ERR_READ_CALLBACK },
        { KHC_ERR_TIMEOUT, EBISU_HTTP_ERR_TIMEOUT },
        { KHC_ERR_CANCELLED, EBISU_HTTP_ERR_CANCELLED },
        { KHC_ERR_INVALID_RESPONSE, EBISU_HTTP_ERR_INVALID_RESPONSE },
    };
    for (const auto& code : codes) {
        INFO( "khc_code_t " << code.first );
        CHECK( _khc_http_code(code.first) == code.second );
    }
}
/* vim:set ts=4 sts=4 sw=4 et fenc=UTF-8 ff=unix: */
