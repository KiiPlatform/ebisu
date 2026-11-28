#include "catch_amalgamated.hpp"
#include "kii.h"

#include <functional>
#include <string>
#include <string.h>
#include <utility>
#include <vector>

// kii sends its requests through the ebisu_http_t it is given, which need not
// be khc: a client of the test's own here, which keeps what it is asked to
// send, and answers as an HTTP/2 client would hand a response over, with a
// status and no status line, and its headers' names in lower case.

namespace {

// Each response the client hands over, interim ones first, with its headers,
// and the final one's body.
struct Response {
    std::vector<std::pair<uint16_t, std::vector<std::string>>> heads;
    std::string body;
};

struct FakeHttp {
    ebisu_http_t base;
    // What the last request asked, copied, as its strings are kii's.
    std::string method;
    std::string host;
    std::string path;
    bool tls = false;
    uint16_t port = 1;
    std::string headers;
    size_t body_length = 0;
    uint32_t timeout_ms = 0;
    std::string body;
    int performs = 0;
    // The answer, or code with no answer.
    Response response;
    ebisu_http_code_t code = EBISU_HTTP_OK;
    bool header_skipped = false;
    ebisu_sock_error_t sock_error = EBISU_SOCK_ERROR_NONE;
    long sock_error_detail = 0;
    // What the handler's callbacks returned.
    bool refused = false;
    bool read_failed = false;
    bool had_reader = false;

    FakeHttp() {
        static const ebisu_http_ops_t ops = { perform_of };
        base.ops = &ops;
    }

    static ebisu_http_code_t perform_of(ebisu_http_t* self, const ebisu_http_request_t* request,
            const ebisu_http_handler_t* handler, ebisu_http_response_t* out) {
        return ((FakeHttp*)self)->perform(request, handler, out);
    }

    ebisu_http_code_t perform(const ebisu_http_request_t* request,
            const ebisu_http_handler_t* handler, ebisu_http_response_t* out) {
        ++performs;
        method = request->method;
        host = request->host;
        path = request->path;
        tls = request->tls;
        port = request->port;
        headers.assign(request->headers != NULL ? request->headers : "", request->headers_length);
        body_length = request->body_length;
        timeout_ms = request->timeout_ms;
        body.clear();
        had_reader = handler->read_body != NULL;
        // Filled whatever perform returns, as the interface has it.
        out->status = 0;
        out->header_skipped = header_skipped;
        out->sock_error = sock_error;
        out->sock_error_detail = sock_error_detail;
        if (handler->read_body != NULL) {
            char buffer[7];
            size_t length = 0;
            do {
                if (!handler->read_body(buffer, sizeof(buffer), &length, handler->userdata)) {
                    read_failed = true;
                    return EBISU_HTTP_ERR_READ_CALLBACK;
                }
                // As a client may, taking out_length for at most what it
                // asked for, as the interface has it.
                body.append(buffer, length);
            } while (length > 0);
        }
        if (code != EBISU_HTTP_OK) {
            return code;
        }
        for (const auto& head : response.heads) {
            refused = refused || !handler->on_response(head.first, handler->userdata);
            out->status = head.first;
            for (const std::string& h : head.second) {
                refused = refused || !handler->on_header(h.data(), h.size(), handler->userdata);
            }
        }
        if (!response.body.empty()) {
            if (!handler->on_body(response.body.data(), response.body.size(), handler->userdata)) {
                return EBISU_HTTP_ERR_BODY_CALLBACK;
            }
        }
        return EBISU_HTTP_OK;
    }
};

struct Client {
    char buff[1024];
    kii_t kii;
    FakeHttp http;

    Client() {
        kii_init(&kii);
        kii_set_site(&kii, "api.example.com");
        kii_set_app_id(&kii, "app");
        kii_set_buff(&kii, buff, sizeof(buff));
        strcpy(kii._author.author_id, "th.1");
        strcpy(kii._author.access_token, "tok");
        kii_set_http(&kii, &http.base);
        // Dates before the source, in 1994, are dates here.
        kii._resp.date._floor = 0;
    }
};

const kii_bucket_t BUCKET = { KII_SCOPE_THING, "th.1", "b" };

}

TEST_CASE( "kii gives the HTTP client each request whole" ) {
    Client c;
    c.http.response = { { { 201, { "content-type: application/json", "etag: \"1\"" } } },
        "{\"objectID\":\"o.1\",\"createdAt\":1,\"dataType\":\"application/json\"}" };
    REQUIRE( kii_set_request_timeout(&c.kii, 30) == KII_ERR_OK );
    kii_object_id_t id;
    CHECK( kii_post_object(&c.kii, &BUCKET, "{\"k\":1}", NULL, &id) == KII_ERR_OK );
    CHECK( strcmp(id.id, "o.1") == 0 );
    CHECK( c.http.method == "POST" );
    CHECK( c.http.host == "api.example.com" );
    CHECK( c.http.path == "/api/apps/app/things/th.1/buckets/b/objects" );
    CHECK( c.http.tls );
    CHECK( c.http.port == 0 );
    CHECK( c.http.timeout_ms == 30000 );
    CHECK( c.http.body == "{\"k\":1}" );
    CHECK( c.http.body_length == c.http.body.size() );
    CHECK( c.http.headers.find("Authorization: Bearer tok\r\n") != std::string::npos );
    CHECK( c.http.headers.size() >= 2 );
    CHECK( c.http.headers.substr(c.http.headers.size() - 2) == "\r\n" );

    SECTION("in plain HTTP when asked") {
        kii_enable_insecure_http(&c.kii, true);
        CHECK( kii_get_object(&c.kii, &BUCKET, "o.1") == KII_ERR_OK );
        CHECK( !c.http.tls );
        CHECK( c.http.method == "GET" );
    }
}

TEST_CASE( "kii sends its requests to the site's port, if one is set" ) {
    Client c;
    c.http.response = { { { 204, {} } }, "" };
    kii_set_http_port(&c.kii, 8443);
    kii_topic_t topic = { KII_SCOPE_THING, "th.1", "t" };
    CHECK( kii_put_topic(&c.kii, &topic) == KII_ERR_OK );
    CHECK( c.http.host == "api.example.com" );
    CHECK( c.http.port == 8443 );

    SECTION("but not to a host given to the call") {
        c.http.response = { { { 204, {} } }, "" };
        CHECK( kii_ti_put_state(&c.kii,
                [](char*, size_t, void*) { return (size_t)0; }, NULL,
                NULL, NULL, "normalizer.example.com") == KII_ERR_OK );
        CHECK( c.http.host == "normalizer.example.com" );
        CHECK( c.http.port == 0 );
    }

    SECTION("and to the scheme's own once it is 0 again") {
        kii_set_http_port(&c.kii, 0);
        CHECK( kii_put_topic(&c.kii, &topic) == KII_ERR_OK );
        CHECK( c.http.port == 0 );
    }
}

TEST_CASE( "kii reads the response the HTTP client hands it, its names in lower case" ) {
    Client c;
    c.http.response = { { { 200, { "etag: \"3\"", "date: Sun, 06 Nov 1994 08:49:37 GMT",
        "content-type: application/json" } } }, "{\"k\":1}" };
    CHECK( kii_get_object(&c.kii, &BUCKET, "o.1") == KII_ERR_OK );
    CHECK( kii_get_resp_status(&c.kii) == 200 );
    CHECK( strcmp(kii_get_etag(&c.kii), "\"3\"") == 0 );
    CHECK( kii_get_resp_date(&c.kii) == 784111777 );
    CHECK( kii_get_resp_body_length(&c.kii) == 7 );
    CHECK( std::string(c.buff, 7) == "{\"k\":1}" );

    SECTION("and an interim response's ETag and date don't stand for the final one's") {
        c.http.response = { { { 103, { "etag: \"9\"", "date: Sun, 06 Nov 1994 08:49:37 GMT" } },
            { 200, {} } }, "{}" };
        CHECK( kii_get_object(&c.kii, &BUCKET, "o.1") == KII_ERR_OK );
        CHECK( kii_get_resp_status(&c.kii) == 200 );
        CHECK( strcmp(kii_get_etag(&c.kii), "") == 0 );
        CHECK( kii_get_resp_date(&c.kii) == -1 );
    }

    SECTION("and a response that refuses is a status, its error read from it") {
        c.http.response = { { { 404,
            { "content-type: application/vnd.kii.ObjectNotFoundException+json" } } },
            "{\"errorCode\":\"OBJECT_NOT_FOUND\"}" };
        CHECK( kii_get_object(&c.kii, &BUCKET, "o.2") == KII_ERR_RESP_STATUS );
        CHECK( kii_get_resp_status(&c.kii) == 404 );
        CHECK( c.kii._resp_kii_error );
    }
}

TEST_CASE( "kii takes a header the HTTP client skipped for an ETag it doesn't know" ) {
    Client c;
    c.http.response = { { { 200, { "content-type: application/json" } } }, "{}" };
    c.http.header_skipped = true;
    CHECK( kii_get_object(&c.kii, &BUCKET, "o.1") == KII_ERR_TOO_LARGE_DATA );
    // Nor when the ETag came all the same.
    c.http.response.heads[0].second.push_back("etag: \"4\"");
    CHECK( kii_get_object(&c.kii, &BUCKET, "o.1") == KII_ERR_OK );
    // And without a header skipped, none is none.
    c.http.header_skipped = false;
    c.http.response.heads[0].second.pop_back();
    CHECK( kii_get_object(&c.kii, &BUCKET, "o.1") == KII_ERR_OK );
}

TEST_CASE( "kii says how a request ended as the HTTP client says" ) {
    const std::pair<ebisu_http_code_t, kii_code_t> codes[] = {
        { EBISU_HTTP_ERR_FAIL, KII_ERR_FAIL },
        { EBISU_HTTP_ERR_CONNECT, KII_ERR_SOCK_CONNECT },
        { EBISU_HTTP_ERR_SEND, KII_ERR_SOCK_SEND },
        { EBISU_HTTP_ERR_RECV, KII_ERR_SOCK_RECV },
        { EBISU_HTTP_ERR_TIMEOUT, KII_ERR_TIMEOUT },
        { EBISU_HTTP_ERR_INVALID_RESPONSE, KII_ERR_INVALID_RESPONSE },
        { EBISU_HTTP_ERR_TOO_LARGE_DATA, KII_ERR_TOO_LARGE_DATA },
        { EBISU_HTTP_ERR_ALLOCATION, KII_ERR_ALLOCATION },
        { EBISU_HTTP_ERR_READ_CALLBACK, KII_ERR_FAIL },
        { EBISU_HTTP_ERR_HEADER_CALLBACK, KII_ERR_HEADER_CALLBACK },
        { EBISU_HTTP_ERR_CANCELLED, KII_ERR_FAIL },
    };
    for (const auto& code : codes) {
        INFO( "ebisu_http_code_t " << code.first );
        Client c;
        c.http.code = code.first;
        kii_topic_t topic = { KII_SCOPE_THING, "th.1", "t" };
        CHECK( kii_put_topic(&c.kii, &topic) == code.second );
    }

    SECTION("and why the connection failed") {
        Client c;
        c.http.code = EBISU_HTTP_ERR_CONNECT;
        c.http.sock_error = EBISU_SOCK_ERROR_VERIFY;
        c.http.sock_error_detail = 18;
        kii_topic_t topic = { KII_SCOPE_THING, "th.1", "t" };
        CHECK( kii_put_topic(&c.kii, &topic) == KII_ERR_SOCK_CONNECT );
        long detail = 0;
        CHECK( kii_get_sock_error(&c.kii, &detail) == EBISU_SOCK_ERROR_VERIFY );
        CHECK( detail == 18 );
        // Cleared by the next call, which got through.
        c.http.code = EBISU_HTTP_OK;
        c.http.sock_error = EBISU_SOCK_ERROR_NONE;
        c.http.sock_error_detail = 0;
        c.http.response = { { { 204, {} } }, "" };
        CHECK( kii_put_topic(&c.kii, &topic) == KII_ERR_OK );
        CHECK( kii_get_sock_error(&c.kii, &detail) == EBISU_SOCK_ERROR_NONE );
        CHECK( detail == 0 );
        // And by one that sends nothing: why it failed is no earlier call's.
        c.http.code = EBISU_HTTP_ERR_CONNECT;
        c.http.sock_error = EBISU_SOCK_ERROR_VERIFY;
        REQUIRE( kii_put_topic(&c.kii, &topic) == KII_ERR_SOCK_CONNECT );
        kii_set_http(&c.kii, NULL);
        CHECK( kii_put_topic(&c.kii, &topic) == KII_ERR_FAIL );
        CHECK( kii_get_sock_error(&c.kii, &detail) == EBISU_SOCK_ERROR_NONE );
        CHECK( kii_get_resp_status(&c.kii) == 0 );
    }

    SECTION("and a body too large for kii's buffer") {
        Client c;
        c.http.response = { { { 200, { "etag: \"1\"" } } }, std::string(2 * sizeof(c.buff), 'x') };
        CHECK( kii_get_object(&c.kii, &BUCKET, "o.1") == KII_ERR_TOO_LARGE_DATA );
    }
}

// The interface has a reader give at most what it is asked for, which a client
// may count on: kii refuses a reader of the application's that gives more,
// rather than pass it on.
TEST_CASE( "kii refuses a body reader of the application's that gives more than it is asked for" ) {
    Client c;
    c.http.response = { { { 204, {} } }, "" };
    REQUIRE( kii_api_call_start(&c.kii, "POST", "/api/x", "application/json", false) == KII_ERR_OK );
    REQUIRE( kii_api_call_set_body_reader(&c.kii,
            [](char*, size_t size, void*) { return size + 1; }, NULL, 10) == KII_ERR_OK );
    CHECK( kii_api_call_run(&c.kii) == KII_ERR_FAIL );
    CHECK( c.http.read_failed );
}

// kii refuses a host that would break the Host header, whatever client it has:
// one may not check it.
TEST_CASE( "kii refuses a host given to a call that HTTP can't carry, sending nothing" ) {
    Client c;
    c.http.response = { { { 204, {} } }, "" };
    const char* const hosts[] = { "normalizer example.com", "normalizer\r\n.example.com" };
    for (const char* host : hosts) {
        INFO( host );
        CHECK( kii_ti_put_state(&c.kii, [](char*, size_t, void*) { return (size_t)0; }, NULL,
                NULL, NULL, host) == KII_ERR_FAIL );
    }
    const std::string long_host(KII_APP_HOST_MAX_SIZE, 'h');
    CHECK( kii_ti_put_state(&c.kii, [](char*, size_t, void*) { return (size_t)0; }, NULL,
            NULL, NULL, long_host.c_str()) == KII_ERR_TOO_LARGE_DATA );
    CHECK( c.http.performs == 0 );
}

// A state call given no reader sends no body, as it did through khc, which
// sent Content-Length: 0 for it: the server's answer says the body is empty.
TEST_CASE( "kii gives the HTTP client no body for a state call without a reader" ) {
    Client c;
    c.http.response = { { { 400, { "content-type: application/vnd.kii.EmptyBodyException+json" } } },
        "{\"errorCode\":\"EMPTY_BODY\"}" };
    CHECK( kii_ti_put_bulk_states(&c.kii, NULL, NULL, NULL, NULL, NULL) == KII_ERR_RESP_STATUS );
    CHECK( c.http.performs == 1 );
    CHECK( !c.http.had_reader );
    CHECK( c.http.body.empty() );
    CHECK( kii_ti_put_state(&c.kii, NULL, NULL, NULL, NULL, NULL) == KII_ERR_RESP_STATUS );
    CHECK( !c.http.had_reader );
}

TEST_CASE( "Without an HTTP client a request fails, sending nothing" ) {
    Client c;
    kii_set_http(&c.kii, NULL);
    kii_topic_t topic = { KII_SCOPE_THING, "th.1", "t" };
    CHECK( kii_put_topic(&c.kii, &topic) == KII_ERR_FAIL );
    CHECK( c.http.performs == 0 );
    // Nor with one that can't perform.
    ebisu_http_ops_t none = { NULL };
    ebisu_http_t broken = { &none };
    kii_set_http(&c.kii, &broken);
    CHECK( kii_put_topic(&c.kii, &topic) == KII_ERR_FAIL );
}
/* vim:set ts=4 sts=4 sw=4 et fenc=UTF-8 ff=unix: */
