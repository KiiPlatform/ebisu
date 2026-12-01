#include "catch_amalgamated.hpp"
#include <khc.h>
#include "secure_socket_impl.h"
#include "khc_state_impl.h"
#include "test_callbacks.h"
#include "picojson.h"
#include <sstream>
#include <string>
#include "../test_env.h"

TEST_CASE( "HTTP Post" ) {
    khc_t http;
    khc_init(&http);

    std::string app_id(APP_ID);
    std::string username = "pass-1234";
    std::string password = "1234";
    std::string path = "/api/apps/" + app_id + "/oauth2/token";
    std::string host(DEFAULT_SITE);
    std::string x_kii_appid = "X-Kii-Appid: " + app_id;
    std::string x_kii_appkey = "X-Kii-Appkey: dummy";
    std::string content_type = "Content-Type: application/vnd.kii.OauthTokenRequest+json";

    khc_set_host(&http, host.c_str());
    khc_set_method(&http, "POST");
    khc_set_path(&http, path.c_str());

    // Prepare Req Body.
    picojson::object o;
    o.insert(std::make_pair("username", username));
    o.insert(std::make_pair("password", password));
    o.insert(std::make_pair("grant_type", "password"));
    picojson::value v(o);
    std::string req_body = v.serialize();

    // Prepare Req Headers.
    const std::string headers = x_kii_appid + "\r\n" + content_type + "\r\n" +
        x_kii_appkey + "\r\n";

    khc_set_req_headers(&http, headers.data(), headers.size());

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
    std::istringstream iss(req_body);
    io_ctx.on_read = [=, &on_read_called, &iss](char *buffer, size_t size, void *userdata) {
        ++on_read_called;
        return iss.read(buffer, size).gcount();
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
    std::ostringstream oss;
    io_ctx.on_write = [=, &on_write_called, &oss](char *buffer, size_t size, void *userdata) {
        ++on_write_called;
        oss.write(buffer, size);
        // printf("ON_WRITE %s", buffer);
        return size;
    };

    khc_code_t res = khc_perform(&http);
    REQUIRE( khc_get_status_code(&http) == 200 );

    // Parse response body.
    auto resp_body = oss.str();
    auto err_str = picojson::parse(v, resp_body);
    REQUIRE ( err_str.empty() );
    REQUIRE ( v.is<picojson::object>() );
    picojson::object obj = v.get<picojson::object>();
    auto access_token = obj.at("access_token");
    REQUIRE ( access_token.is<std::string>() );
    REQUIRE ( !access_token.get<std::string>().empty() );

    REQUIRE( res == KHC_ERR_OK );
    REQUIRE( on_read_called == 2 );
    REQUIRE( on_header_called > 1 );
    REQUIRE( on_write_called >= 1 );
}
