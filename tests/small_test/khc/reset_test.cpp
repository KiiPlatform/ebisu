#include "catch_amalgamated.hpp"
#include "khc.h"
#include "khc_impl.h"
#include "test_http_script.h"

#include <string>
#include <string.h>

TEST_CASE( "khc_reset_except_request sends the same request again" ) {
    khc_t http;
    khc_init(&http);
    test_http_script::HttpScript script;
    script.attach(&http);

    const std::string body = "{\"k\":1}";
    size_t body_pos = 0;
    std::string received;
    test_callbacks::IOCtx io;
    io.on_read = [&](char* buffer, size_t size, void*) {
        size_t n = body.size() - body_pos;
        if (n > size) {
            n = size;
        }
        memcpy(buffer, body.data() + body_pos, n);
        body_pos += n;
        return n;
    };
    io.on_write = [&](char* buffer, size_t size, void*) {
        received.append(buffer, size);
        return size;
    };
    io.on_header = [](char*, size_t size, void*) { return size; };
    khc_set_cb_read(&http, test_callbacks::cb_read, &io);
    khc_set_cb_write(&http, test_callbacks::cb_write, &io);
    khc_set_cb_header(&http, test_callbacks::cb_header, &io);

    khc_set_host(&http, "api.kii.com");
    khc_set_method(&http, "POST");
    khc_set_path(&http, "/x");
    const char headers[] = "X-Test: 1\r\n";
    khc_set_req_headers(&http, headers, strlen(headers));

    // The first response is chunked and the second is not: state left over from
    // reading the first would misread the second.
    script.responses = {
        "HTTP/1.1 401 Unauthorized\r\n"
        "Transfer-Encoding: chunked\r\n"
        "\r\n"
        "7\r\n{\"e\":1}\r\n0\r\n\r\n",
        test_http_script::http_response(200, "{\"ok\":true}")
    };

    REQUIRE( khc_perform(&http) == KHC_ERR_OK );
    REQUIRE( khc_get_status_code(&http) == 401 );
    REQUIRE( received == "{\"e\":1}" );

    khc_reset_except_request(&http);
    REQUIRE( khc_get_status_code(&http) == 0 );
    body_pos = 0;
    received.clear();

    REQUIRE( khc_perform(&http) == KHC_ERR_OK );
    REQUIRE( khc_get_status_code(&http) == 200 );
    REQUIRE( received == "{\"ok\":true}" );

    REQUIRE( script.requests.size() == 2 );
    REQUIRE( script.requests[0] == script.requests[1] );
    REQUIRE( test_http_script::contains(script.requests[1], "POST /x HTTP/1.1\r\n") );
    REQUIRE( test_http_script::contains(script.requests[1], "X-Test: 1\r\n") );
    REQUIRE( test_http_script::contains(script.requests[1], body) );
}

TEST_CASE( "khc_get_close_failed says what the last request's close did" ) {
    khc_t http;
    khc_init(&http);
    test_http_script::HttpScript script;
    script.attach(&http);
    test_callbacks::IOCtx io;
    io.on_write = [](char*, size_t size, void*) { return size; };
    io.on_header = [](char*, size_t size, void*) { return size; };
    khc_set_cb_write(&http, test_callbacks::cb_write, &io);
    khc_set_cb_header(&http, test_callbacks::cb_header, &io);
    khc_set_host(&http, "api.kii.com");
    khc_set_method(&http, "POST");
    khc_set_path(&http, "/x");
    khc_set_req_headers(&http, NULL, 0);
    const auto close_fails = [](void*) { return EBISU_SOCK_FAIL; };
    const auto close_works = [](void*) { return EBISU_SOCK_OK; };
    script.responses = {
        test_http_script::http_response(200, "{}"),
        test_http_script::http_response(200, "{}"),
        test_http_script::http_response(200, "{}"),
    };

    CHECK_FALSE( khc_get_close_failed(&http) );

    script.ctx.on_close = close_fails;
    REQUIRE( khc_perform(&http) == KHC_ERR_OK );
    CHECK( khc_get_status_code(&http) == 200 );
    CHECK( khc_get_close_failed(&http) );

    khc_reset_except_request(&http);
    CHECK_FALSE( khc_get_close_failed(&http) );

    REQUIRE( khc_perform(&http) == KHC_ERR_OK );
    CHECK( khc_get_close_failed(&http) );

    // A response is read the same whether or not the khc was reset first.
    script.ctx.on_close = close_works;
    khc_perform(&http);
    CHECK_FALSE( khc_get_close_failed(&http) );
}

namespace {

// The request every khc in the next test is given, and what it reads the body
// from and writes the response to.
struct Request {
    test_http_script::HttpScript script;
    test_callbacks::IOCtx io;
    const char* headers = "X-Test: 1\r\n";
    char stream_buff[64];
    char resp_header_buff[256];

    Request() {
        io.on_read = [](char*, size_t, void*) { return (size_t)0; };
        io.on_write = [](char*, size_t size, void*) { return size; };
        io.on_header = [](char*, size_t size, void*) { return size; };
    }

    Request(const Request&) = delete;
    Request& operator=(const Request&) = delete;

    // Everything a request consists of: what kii sets for each one, and the
    // callbacks and settings it keeps across them.
    void set(khc_t* http, bool own_buffers) {
        script.attach(http);
        khc_set_cb_read(http, test_callbacks::cb_read, &io);
        khc_set_cb_write(http, test_callbacks::cb_write, &io);
        khc_set_cb_header(http, test_callbacks::cb_header, &io);
        khc_enable_insecure(http, false);
        khc_enable_absolute_target(http, false);
        khc_set_system(http, NULL);
        khc_set_logger(http, NULL);
        khc_set_timeout_ms(http, 0);
        khc_set_cb_continue(http, NULL, NULL);
        // A setting too: khc_init() makes it and resets keep it. There is no
        // function to change it.
        http->_resp_date._floor = 0;
        // khc_init() makes these too, and the resets keep them: what khc does
        // as an ebisu_http_t, and its handler, which only a request performed
        // through it sets, while it is.
        http->base.ops = &_khc_http_ops;
        http->_handler = NULL;
        khc_set_host(http, "api.kii.com");
        khc_set_port(http, 0);
        khc_set_method(http, "PUT");
        khc_set_path(http, "/x");
        khc_set_req_headers(http, headers, strlen(headers));
        khc_set_req_body_length(http, KHC_REQ_BODY_LENGTH_UNKNOWN);
        if (own_buffers) {
            khc_set_stream_buff(http, stream_buff, sizeof(stream_buff));
            khc_set_resp_header_buff(http, resp_header_buff, sizeof(resp_header_buff));
        } else {
            khc_set_stream_buff(http, NULL, 0);
            khc_set_resp_header_buff(http, NULL, 0);
        }
    }

    // Filled before khc_init(), which leaves the padding alone, so that two
    // set up alike compare equal byte for byte.
    void init(khc_t* http, bool own_buffers, unsigned char fill) {
        memset(http, fill, sizeof(*http));
        khc_init(http);
        set(http, own_buffers);
    }
};

}

// Every member of struct khc either belongs to the request, which
// khc_reset_except_request() keeps, or to the exchange, which it puts back as
// khc_init() leaves it. The two are compared whole, so that a member added
// later and left out of khc_reset_except_request() fails here rather than
// misreading the response to a request sent again.
TEST_CASE( "khc_reset_except_request leaves khc as if the request were new" ) {
    const std::string responses[] = {
        "HTTP/1.1 401 Unauthorized\r\n"
        "Transfer-Encoding: chunked\r\n"
        "\r\n"
        "7\r\n{\"e\":1}\r\n0\r\n\r\n",
        test_http_script::http_response(401, "{\"e\":1}"),
    };
    for (const std::string& response : responses) {
        for (bool own_buffers : { true, false }) {
            INFO("own buffers " << own_buffers << ", response " << response);
            Request req;
            khc_t used;
            khc_t fresh;
            req.init(&used, own_buffers, 0);
            req.init(&fresh, own_buffers, 0);

            req.script.responses = { response };
            REQUIRE( khc_perform(&used) == KHC_ERR_OK );
            REQUIRE( khc_get_status_code(&used) == 401 );
            khc_reset_except_request(&used);

            // Named first, for a failure that says which. The char* members
            // are compared as pointers: given a char*, Catch prints the string
            // it points to, and these point into buffers that need not hold one.
            CHECK( used._state == fresh._state );
            CHECK( used._req_head_part == fresh._req_head_part );
            CHECK( used._req_head_offset == fresh._req_head_offset );
            CHECK( used._read_req_end == fresh._read_req_end );
            CHECK( used._req_body_length == fresh._req_body_length );
            CHECK( used._req_body_left == fresh._req_body_left );
            CHECK( used._req_frame_start == fresh._req_frame_start );
            CHECK( used._req_frame_size == fresh._req_frame_size );
            CHECK( used._resp_header_read_size == fresh._resp_header_read_size );
            CHECK( used._status_code == fresh._status_code );
            CHECK( used._chunked_resp == fresh._chunked_resp );
            CHECK( used._chunk_size == fresh._chunk_size );
            CHECK( used._chunk_size_written == fresh._chunk_size_written );
            CHECK( used._resp_content_length == fresh._resp_content_length );
            CHECK( used._resp_has_content_length == fresh._resp_has_content_length );
            CHECK( used._resp_body_received == fresh._resp_body_received );
            CHECK( used._trailer_end_matched == fresh._trailer_end_matched );
            CHECK( used._read_end == fresh._read_end );
            CHECK( used._body_read_size == fresh._body_read_size );
            CHECK( used._sent_length == fresh._sent_length );
            CHECK( used._result == fresh._result );
            CHECK( used._close_failed == fresh._close_failed );
            CHECK( used._started_ms == fresh._started_ms );
            CHECK( used._again == fresh._again );
            CHECK( (const void*)used._stream_buff == (const void*)fresh._stream_buff );
            CHECK( (const void*)used._resp_header_buff == (const void*)fresh._resp_header_buff );
            // And whole, for a member not named here.
            REQUIRE( memcmp(&used, &fresh, sizeof(khc_t)) == 0 );
        }
    }
}

// The same from the other side, for a member an exchange happens to leave as
// khc_init() does. Every member of this khc starts as garbage and is given only
// the request and what khc_perform() leaves of buffers it allocated. A member
// added later that is neither part of the request nor reset by
// khc_reset_except_request() stays garbage, and fails here until it is one or
// the other.
TEST_CASE( "khc_reset_except_request resets all that the request does not set" ) {
    for (bool own_buffers : { true, false }) {
        INFO("own buffers " << own_buffers);
        Request req;
        khc_t used;
        khc_t fresh;
        req.init(&fresh, own_buffers, 0xA5);
        memset(&used, 0xA5, sizeof(used));
        req.set(&used, own_buffers);
        used._stream_buff_allocated = false;
        used._resp_header_buff_allocated = false;

        khc_reset_except_request(&used);
        REQUIRE( memcmp(&used, &fresh, sizeof(khc_t)) == 0 );
    }
}

// Without khc_reset_except_request() in between, khc_perform() read the next
// response with what the last one had left behind: a Content-Length body's
// count of the bytes received, or a close-delimited body's end of stream, and
// ended the next body early, returning KHC_ERR_OK. It now starts afresh.
// The port is part of the request, as the host is.
TEST_CASE( "khc_reset_except_cb clears the port, and khc_reset_except_request keeps it" ) {
    khc_t http;
    khc_init(&http);
    test_http_script::HttpScript script;
    script.attach(&http);
    test_callbacks::IOCtx io;
    io.on_write = [](char*, size_t size, void*) { return size; };
    io.on_header = [](char*, size_t size, void*) { return size; };
    const std::string ok = "HTTP/1.1 204 No Content\r\n\r\n";
    script.responses = { ok, ok, ok };
    uint16_t port = 0;
    auto connect = script.ctx.on_connect;
    script.ctx.on_connect = [&](void* ctx, const char* host, uint16_t p) {
        port = p;
        return connect(ctx, host, p);
    };
    auto set = [&]() {
        khc_set_cb_write(&http, test_callbacks::cb_write, &io);
        khc_set_cb_header(&http, test_callbacks::cb_header, &io);
        khc_set_host(&http, "api.kii.com");
        khc_set_method(&http, "GET");
        khc_set_path(&http, "/x");
    };
    set();
    khc_set_port(&http, 8443);
    REQUIRE( khc_perform(&http) == KHC_ERR_OK );
    CHECK( port == 8443 );
    khc_reset_except_request(&http);
    REQUIRE( khc_perform(&http) == KHC_ERR_OK );
    CHECK( port == 8443 );
    CHECK( test_http_script::contains(script.requests[1], "\r\nHOST: api.kii.com:8443\r\n") );
    khc_reset_except_cb(&http);
    set();
    REQUIRE( khc_perform(&http) == KHC_ERR_OK );
    CHECK( port == 443 );
    CHECK( test_http_script::contains(script.requests[2], "\r\nHOST: api.kii.com\r\n") );
}

TEST_CASE( "khc_perform starts afresh after a response, without a reset" ) {
    const std::string first_body(2000, 'a');
    const std::string next_body(1500, 'b');
    const std::string first[] = {
        test_http_script::http_response(200, first_body),
        "HTTP/1.1 200 OK\r\n\r\n" + first_body,
    };
    const std::string next[] = {
        test_http_script::http_response(201, next_body),
        "HTTP/1.1 201 Created\r\n\r\n" + next_body,
    };
    const int i = GENERATE(0, 1);
    const int j = GENERATE(0, 1);
    CAPTURE( i, j );

    khc_t http;
    khc_init(&http);
    test_http_script::HttpScript script;
    script.attach(&http);
    std::string received;
    test_callbacks::IOCtx io;
    io.on_write = [&](char* buffer, size_t size, void*) {
        received.append(buffer, size);
        return size;
    };
    io.on_header = [](char*, size_t size, void*) { return size; };
    khc_set_cb_write(&http, test_callbacks::cb_write, &io);
    khc_set_cb_header(&http, test_callbacks::cb_header, &io);
    khc_set_host(&http, "api.kii.com");
    khc_set_method(&http, "GET");
    khc_set_path(&http, "/x");
    // The third connection is refused.
    script.responses = { first[i], next[j], "" };

    REQUIRE( khc_perform(&http) == KHC_ERR_OK );
    REQUIRE( received == first_body );
    received.clear();

    CHECK( khc_perform(&http) == KHC_ERR_OK );
    CHECK( khc_get_status_code(&http) == 201 );
    CHECK( received.size() == next_body.size() );
    CHECK( received == next_body );
    REQUIRE( script.requests.size() == 2 );
    CHECK( script.requests[0] == script.requests[1] );

    // A request that fails before reaching the server has no status code of
    // the one before.
    CHECK( khc_perform(&http) == KHC_ERR_SOCK_CONNECT );
    CHECK( khc_get_status_code(&http) == 0 );
}

