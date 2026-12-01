#include "catch_amalgamated.hpp"
#include <khc.h>
#include "secure_socket_impl.h"
#include "khc_state_impl.h"
#include "test_callbacks.h"
#include <string>

TEST_CASE( "HTTP Get" ) {
    khc_t http;
    khc_init(&http);
    khc_set_host(&http, "api-jp.kii.com");
    khc_set_method(&http, "GET");
    khc_set_method(&http, "");
    khc_set_req_headers(&http, NULL, 0);

    ebisu::ltest::ssl::SSLData s_ctx;
#ifdef PLAIN_HTTP
    khc_enable_insecure(&http, true);
    khc_set_socket(&http, s_ctx.tcp());
#else
    khc_set_socket(&http, s_ctx.tls());
#endif

    test_callbacks::IOCtx io_ctx;
    khc_set_cb_read(&http, test_callbacks::cb_read, &io_ctx);
    khc_set_cb_write(&http, test_callbacks::cb_write, &io_ctx);
    khc_set_cb_header(&http, test_callbacks::cb_header, &io_ctx);

    int on_read_called = 0;
    io_ctx.on_read = [=, &on_read_called](char *buffer, size_t size, void *userdata) {
        ++on_read_called;
        // No req body.
        return 0;
    };

    int on_header_called = 0;
    io_ctx.on_header = [=, &on_header_called](char *buffer, size_t size, void *userdata) {
        ++on_header_called;
        // Ignore resp headers.
        std::string str(buffer, size);
        printf("%s\n", str.c_str());
        return size;
    };

    int on_write_called = 0;
    io_ctx.on_write = [=, &on_write_called](char *buffer, size_t size, void *userdata) {
        ++on_write_called;
        REQUIRE ( size == 2 );
        REQUIRE ( strncmp(buffer, "{}", 2) == 0 );
        return size;
    };

    khc_code_t res = khc_perform(&http);
    REQUIRE( res == KHC_ERR_OK );
    REQUIRE( khc_get_status_code(&http) == 404 );
    // A GET sends no body, so the read callback is not called.
    REQUIRE( on_read_called == 0 );
    REQUIRE( on_header_called > 1 );
    REQUIRE( on_write_called == 1 );
}
