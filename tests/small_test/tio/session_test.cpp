#include "catch_amalgamated.hpp"
#include "tio.h"
#include "tio_impl.h"
#include "command_parser.h"
#include "test_http_script.h"
#include "test_task_needs.h"

#include <string>
#include <vector>
#include <string.h>

using test_http_script::contains;
using test_http_script::http_response;

namespace {

// Its lock does nothing.
struct Platform {
    uint64_t now_ms;
    std::vector<kii_author_t> updates;
    test_callbacks::LockCtx lock;
    test_callbacks::SystemCtx system;
    Platform() : now_ms(0) {
        system.on_monotonic_ms = [this] { return now_ms; };
    }
};

void cb_updated(const kii_author_t* author, void* userdata) {
    ((Platform*)userdata)->updates.push_back(*author);
}

void init_session(kii_session_t* session, Platform* platform) {
    kii_session_init(session);
    kii_session_set_lock(session, platform->lock.get());
    kii_session_set_system(session, platform->system.system());
    kii_session_set_cb_author_updated(session, cb_updated, platform);
    kii_session_set_password(session, "vid", "pw");
    kii_author_t author;
    memset(&author, 0, sizeof(author));
    strcpy(author.author_id, "th.1");
    strcpy(author.access_token, "at1");
    kii_session_set_author(session, &author);
}

const std::string REFUSED = http_response(403, "{\"errorCode\":\"WRONG_TOKEN\"}");
// tio renews by onboarding again, a single request authorized with the app's
// ID.
const std::string ONBOARDED = http_response(200, "{\"accessToken\":\"at2\",\"thingID\":\"th.1\"}");
const char ONBOARDING_LINE[] = "POST /thing-if/apps/app/onboardings HTTP/1.1";
// "app:dummy"
const char APP_CREDENTIALS[] = "Authorization: Basic YXBwOmR1bW15\r\n";
const std::string NO_CONTENT = http_response(204, "");

struct State {
    std::string json;
    size_t pos;
    int size_calls;
};

size_t state_size(void* userdata) {
    State* state = (State*)userdata;
    ++state->size_calls;
    state->pos = 0;
    return state->json.size();
}

size_t read_state(char* buffer, size_t size, void* userdata) {
    State* state = (State*)userdata;
    size_t n = state->json.size() - state->pos;
    if (n > size) {
        n = size;
    }
    memcpy(buffer, state->json.data() + state->pos, n);
    state->pos += n;
    return n;
}

ebisu_task_code_t cb_task_not_started(const char*, EBISU_TASK_ENTRY, void*, void*) {
    return EBISU_TASK_OK;
}

}

TEST_CASE( "The updater uploads again when its token was renewed" ) {
    Platform platform;
    kii_session_t session;
    init_session(&session, &platform);

    tio_updater_t updater;
    tio_updater_init(&updater);
    char buff[2048];
    tio_updater_set_app(&updater, "app", "api.kii.com");
    tio_updater_set_http_buff(&updater, buff, sizeof(buff));
    tio_updater_set_system(&updater, test_callbacks::delay_only_system());
    test_http_script::HttpScript http;
    http.attach(&updater._kii);
    REQUIRE( tio_updater_set_session(&updater, &session) == TIO_ERR_OK );
    // tio's tokens come from onboarding, and are renewed by onboarding again.
    REQUIRE( session._renew_mode == KII_RENEW_BY_ONBOARDING );

    State state = { "{\"alias\":{\"power\":true}}", 0, 0 };
    updater._cb_state_size = state_size;
    updater._cb_state_size_data = &state;
    updater._state_reader = read_state;
    updater._state_reader_data = &state;

    SECTION("renewed") {
        http.responses = { REFUSED, ONBOARDED, NO_CONTENT };
        REQUIRE( _tio_updater_upload(&updater) == KII_ERR_OK );

        // The reader was started over for the second upload.
        REQUIRE( state.size_calls == 2 );
        REQUIRE( http.requests.size() == 3 );
        REQUIRE( contains(http.requests[0], "Authorization: Bearer at1\r\n") );
        REQUIRE( contains(http.requests[0], state.json) );
        REQUIRE( contains(http.requests[1], ONBOARDING_LINE) );
        REQUIRE( contains(http.requests[1], APP_CREDENTIALS) );
        REQUIRE( contains(http.requests[2], "Authorization: Bearer at2\r\n") );
        REQUIRE( contains(http.requests[2], state.json) );
        REQUIRE( platform.updates.size() == 1 );
    }

    SECTION("not renewed: no point uploading again") {
        http.responses = { REFUSED, http_response(400, "{\"errorCode\":\"WRONG_PASSWORD\"}") };
        REQUIRE( _tio_updater_upload(&updater) == KII_ERR_RESP_STATUS );
        REQUIRE( state.size_calls == 1 );
        REQUIRE( http.requests.size() == 2 );
    }
}

namespace {

bool cb_action(
        tio_action_t* action,
        tio_action_err_t* err,
        tio_action_result_data_t* data,
        void* userdata) {
    err->err_message[0] = '\0';
    data->json[0] = '\0';
    ++(*(int*)userdata);
    return true;
}

}

TEST_CASE( "A command's results are sent again after the token is renewed" ) {
    Platform platform;
    kii_session_t session;
    init_session(&session, &platform);

    tio_handler_t handler;
    tio_handler_init(&handler);
    // 1024 bytes, as tio.h has "typically" enough, leave the renewal by
    // onboarding, about 1150 bytes, too little room after the results.
    const size_t size = GENERATE(as<size_t>(), 2048, 1024);
    INFO( "buffer of " << size );
    char buff[2048];
    tio_handler_set_app(&handler, "app", "api.kii.com");
    tio_handler_set_http_buff(&handler, buff, size);
    tio_handler_set_system(&handler, test_callbacks::delay_only_system());
    test_http_script::HttpScript http;
    http.attach(&handler._kii);
    REQUIRE( tio_handler_set_session(&handler, &session) == TIO_ERR_OK );

    http.responses = { REFUSED, ONBOARDED, NO_CONTENT };
    int called = 0;
    const std::string command =
        "{\"commandID\":\"cmd1\",\"actions\":[{\"alias1\":[{\"turnPower\":true}]}]}";
    REQUIRE( _handle_command(&handler, command.c_str(), command.length(), cb_action, &called) == TIO_ERR_OK );

    // The action ran once; only its results were sent twice.
    REQUIRE( called == 1 );
    REQUIRE( http.requests.size() == 3 );
    const char result[] = "{\"turnPower\":{\"succeeded\":true}}";
    REQUIRE( contains(http.requests[0], "Authorization: Bearer at1\r\n") );
    REQUIRE( contains(http.requests[0], result) );
    REQUIRE( contains(http.requests[1], ONBOARDING_LINE) );
    REQUIRE( contains(http.requests[1], APP_CREDENTIALS) );
    REQUIRE( contains(http.requests[2],
                "PUT /thing-if/apps/app/targets/thing:th.1/commands/cmd1/action-results HTTP/1.1") );
    REQUIRE( contains(http.requests[2], "Authorization: Bearer at2\r\n") );
    REQUIRE( contains(http.requests[2], result) );
    REQUIRE( kii_get_resp_status(&handler._kii) == 204 );
}

// The path of a command's results took the thing's ID from the handler's own
// copy of the author, as of its last request, where its Authorization header
// took the session's: a thing onboarded through the updater since sent its
// results with its new token to the thing the handler had before.
TEST_CASE( "A command's results go to the session's thing" ) {
    Platform platform;
    kii_session_t session;
    init_session(&session, &platform);

    tio_handler_t handler;
    tio_handler_init(&handler);
    char buff[2048];
    tio_handler_set_app(&handler, "app", "api.kii.com");
    tio_handler_set_http_buff(&handler, buff, sizeof(buff));
    tio_handler_set_system(&handler, test_callbacks::delay_only_system());
    test_http_script::HttpScript http;
    http.attach(&handler._kii);
    REQUIRE( tio_handler_set_session(&handler, &session) == TIO_ERR_OK );

    tio_updater_t updater;
    tio_updater_init(&updater);
    char ubuff[2048];
    tio_updater_set_app(&updater, "app", "api.kii.com");
    tio_updater_set_http_buff(&updater, ubuff, sizeof(ubuff));
    tio_updater_set_system(&updater, test_callbacks::delay_only_system());
    test_http_script::HttpScript uhttp;
    uhttp.attach(&updater._kii);
    REQUIRE( tio_updater_set_session(&updater, &session) == TIO_ERR_OK );
    uhttp.responses = { http_response(200, "{\"accessToken\":\"at2\",\"thingID\":\"th.2\"}") };
    REQUIRE( tio_updater_onboard(&updater, "vid", "pw", NULL, NULL, NULL, NULL) == TIO_ERR_OK );

    http.responses = { NO_CONTENT };
    int called = 0;
    const std::string command =
        "{\"commandID\":\"cmd1\",\"actions\":[{\"alias1\":[{\"turnPower\":true}]}]}";
    REQUIRE( _handle_command(&handler, command.c_str(), command.length(), cb_action, &called) == TIO_ERR_OK );
    REQUIRE( http.requests.size() == 1 );
    CHECK( contains(http.requests[0],
                "PUT /thing-if/apps/app/targets/thing:th.2/commands/cmd1/action-results HTTP/1.1") );
    CHECK( contains(http.requests[0], "Authorization: Bearer at2\r\n") );
}

// As kii refuses one for its own paths, before any of the command's actions
// runs: its results would have gone to another path than the thing's.
TEST_CASE( "A command for a thing whose ID can't be a path segment is refused" ) {
    Platform platform;
    kii_session_t session;
    init_session(&session, &platform);
    kii_author_t author;
    memset(&author, 0, sizeof(author));
    strcpy(author.author_id, "th.1/../th.2");
    strcpy(author.access_token, "at1");
    kii_session_set_author(&session, &author);

    tio_handler_t handler;
    tio_handler_init(&handler);
    char buff[2048];
    tio_handler_set_app(&handler, "app", "api.kii.com");
    tio_handler_set_http_buff(&handler, buff, sizeof(buff));
    tio_handler_set_system(&handler, test_callbacks::delay_only_system());
    test_http_script::HttpScript http;
    http.attach(&handler._kii);
    REQUIRE( tio_handler_set_session(&handler, &session) == TIO_ERR_OK );

    http.responses = { NO_CONTENT };
    int called = 0;
    const std::string command =
        "{\"commandID\":\"cmd1\",\"actions\":[{\"alias1\":[{\"turnPower\":true}]}]}";
    CHECK( _handle_command(&handler, command.c_str(), command.length(), cb_action, &called) ==
            TIO_ERR_FAIL );
    CHECK( called == 0 );
    CHECK( http.requests.empty() );
}

TEST_CASE( "With a session, start takes the session's author" ) {
    Platform platform;
    kii_session_t session;
    init_session(&session, &platform);

    char buff[64];
    tio_handler_t handler;
    tio_handler_init(&handler);
    test_task_needs::set_push_needs(&handler._kii, buff, sizeof(buff));
    test_callbacks::SystemCtx handler_sys;
    handler_sys.on_task_create = [&](const char* name, EBISU_TASK_ENTRY entry, void* entry_param) {
        return cb_task_not_started(name, entry, entry_param, NULL);
    };
    tio_handler_set_system(&handler, handler_sys.system());
    REQUIRE( tio_handler_set_session(&handler, &session) == TIO_ERR_OK );

    // Changed since it was attached, as onboarding through the other task
    // would.
    kii_author_t renewed;
    memset(&renewed, 0, sizeof(renewed));
    strcpy(renewed.author_id, "th.1");
    strcpy(renewed.access_token, "at2");
    kii_session_set_author(&session, &renewed);

    REQUIRE( tio_handler_start(&handler, NULL, cb_action, NULL) == TIO_ERR_OK );
    REQUIRE( std::string(handler._kii._author.access_token) == "at2" );

    tio_updater_t updater;
    tio_updater_init(&updater);
    test_task_needs::set_updater_needs(&updater._kii, buff, sizeof(buff));
    test_callbacks::SystemCtx updater_sys;
    updater_sys.on_task_create = [&](const char* name, EBISU_TASK_ENTRY entry, void* entry_param) {
        return cb_task_not_started(name, entry, entry_param, NULL);
    };
    tio_updater_set_system(&updater, updater_sys.system());
    tio_updater_set_interval(&updater, 60);
    REQUIRE( tio_updater_set_session(&updater, &session) == TIO_ERR_OK );
    REQUIRE( tio_updater_start(&updater, NULL, state_size, NULL, read_state, NULL) == TIO_ERR_OK );
    REQUIRE( std::string(updater._kii._author.access_token) == "at2" );
}

// The getters return a pointer to the kii_t's own copy, which stays as it was
// until that kii_t's next request, and which its task may be writing.
TEST_CASE( "The author comes from the session, however the other renewed it" ) {
    Platform platform;
    kii_session_t session;
    init_session(&session, &platform);

    tio_handler_t handler;
    tio_handler_init(&handler);
    REQUIRE( tio_handler_set_session(&handler, &session) == TIO_ERR_OK );
    tio_updater_t updater;
    tio_updater_init(&updater);
    REQUIRE( tio_updater_set_session(&updater, &session) == TIO_ERR_OK );

    kii_author_t renewed;
    memset(&renewed, 0, sizeof(renewed));
    strcpy(renewed.author_id, "th.1");
    strcpy(renewed.access_token, "at2");
    kii_session_set_author(&session, &renewed);

    tio_author_t author;
    memset(&author, 0, sizeof(author));
    tio_handler_copy_author(&handler, &author);
    CHECK( std::string(author.access_token) == "at2" );

    memset(&author, 0, sizeof(author));
    tio_updater_copy_author(&updater, &author);
    CHECK( std::string(author.access_token) == "at2" );
}

TEST_CASE( "Without a session, the author is what onboarding left" ) {
    tio_handler_t handler;
    tio_handler_init(&handler);
    strcpy(handler._kii._author.access_token, "at1");
    tio_updater_t updater;
    tio_updater_init(&updater);
    strcpy(updater._kii._author.access_token, "at2");

    tio_author_t author;
    tio_handler_copy_author(&handler, &author);
    CHECK( std::string(author.access_token) == "at1" );
    tio_updater_copy_author(&updater, &author);
    CHECK( std::string(author.access_token) == "at2" );

    CHECK( std::string(tio_handler_get_author(&handler)->access_token) == "at1" );
    CHECK( std::string(tio_updater_get_author(&updater)->access_token) == "at2" );
}

TEST_CASE( "Without a session, start needs an author" ) {
    tio_handler_t handler;
    tio_handler_init(&handler);
    test_callbacks::SystemCtx handler_sys;
    handler_sys.on_task_create = [&](const char* name, EBISU_TASK_ENTRY entry, void* entry_param) {
        return cb_task_not_started(name, entry, entry_param, NULL);
    };
    tio_handler_set_system(&handler, handler_sys.system());
    REQUIRE( tio_handler_start(&handler, NULL, cb_action, NULL) == TIO_ERR_FAIL );

    tio_updater_t updater;
    tio_updater_init(&updater);
    test_callbacks::SystemCtx updater_sys;
    updater_sys.on_task_create = [&](const char* name, EBISU_TASK_ENTRY entry, void* entry_param) {
        return cb_task_not_started(name, entry, entry_param, NULL);
    };
    tio_updater_set_system(&updater, updater_sys.system());
    tio_updater_set_interval(&updater, 60);
    REQUIRE( tio_updater_start(&updater, NULL, state_size, NULL, read_state, NULL) == TIO_ERR_FAIL );
}

TEST_CASE( "tio refuses a session without the lock or the clock" ) {
    kii_session_t session;
    kii_session_init(&session);
    tio_handler_t handler;
    tio_handler_init(&handler);
    REQUIRE( tio_handler_set_session(&handler, &session) == TIO_ERR_FAIL );
    tio_updater_t updater;
    tio_updater_init(&updater);
    REQUIRE( tio_updater_set_session(&updater, &session) == TIO_ERR_FAIL );
}

namespace {

struct LockedAction {
    int* depth;
    std::vector<int> depths;
};

bool cb_action_noting_lock(
        tio_action_t* action,
        tio_action_err_t* err,
        tio_action_result_data_t* data,
        void* userdata) {
    LockedAction* noted = (LockedAction*)userdata;
    err->err_message[0] = '\0';
    data->json[0] = '\0';
    noted->depths.push_back(*noted->depth);
    return true;
}

}

// tio_handler_handle_command() may be another task's, while the handler's
// makes requests of its own with the same socket and buffers.
TEST_CASE( "A command is handled, and its results sent, holding the handler's HTTP lock" ) {
    tio_handler_t handler;
    tio_handler_init(&handler);
    char buff[2048];
    tio_handler_set_app(&handler, "app", "api.kii.com");
    tio_handler_set_http_buff(&handler, buff, sizeof(buff));
    tio_handler_set_system(&handler, test_callbacks::delay_only_system());
    strcpy(handler._kii._author.author_id, "th.1");
    strcpy(handler._kii._author.access_token, "at1");
    test_http_script::HttpScript http;
    http.attach(&handler._kii);
    int depth = 0;
    int taken = 0;
    test_callbacks::LockCtx lock;
    lock.on_lock = [&]() { ++depth; ++taken; };
    lock.on_unlock = [&]() { --depth; };
    std::vector<int> depth_at_connect;
    http.on_connect = [&](size_t) { depth_at_connect.push_back(depth); };
    LockedAction noted = { &depth, {} };
    const std::string command =
        "{\"commandID\":\"cmd1\",\"actions\":[{\"alias1\":[{\"turnPower\":true}]}]}";

    SECTION("with the lock set") {
        tio_handler_set_http_lock(&handler, lock.get());
        CHECK( handler._kii._http_lock == lock.get() );
        http.responses = { NO_CONTENT };
        REQUIRE( tio_handler_handle_command(&handler, command.c_str(), command.length(),
                    cb_action_noting_lock, &noted) == TIO_ERR_OK );
        CHECK( depth == 0 );
        CHECK( taken == 1 );
        CHECK( noted.depths == std::vector<int>({ 1 }) );
        CHECK( depth_at_connect == std::vector<int>({ 1 }) );
    }

    SECTION("released for a command refused, and for results that couldn't be sent") {
        tio_handler_set_http_lock(&handler, lock.get());
        const std::string malformed = "{\"commandID\":1}";
        CHECK( tio_handler_handle_command(&handler, malformed.c_str(), malformed.length(),
                    cb_action_noting_lock, &noted) == TIO_ERR_PARSE_JSON );
        CHECK( depth == 0 );
        http.responses = { "" };
        CHECK( tio_handler_handle_command(&handler, command.c_str(), command.length(),
                    cb_action_noting_lock, &noted) != TIO_ERR_OK );
        CHECK( depth == 0 );
        CHECK( taken == 2 );
    }

    SECTION("without one, as before") {
        http.responses = { NO_CONTENT };
        REQUIRE( tio_handler_handle_command(&handler, command.c_str(), command.length(),
                    cb_action_noting_lock, &noted) == TIO_ERR_OK );
        CHECK( taken == 0 );
        CHECK( noted.depths == std::vector<int>({ 0 }) );
    }
}

TEST_CASE( "A response tio can't read is TIO_ERR_INVALID_RESPONSE" ) {
    CHECK( _tio_convert_code(KII_ERR_INVALID_RESPONSE) == TIO_ERR_INVALID_RESPONSE );

    tio_updater_t updater;
    tio_updater_init(&updater);
    char buff[2048];
    tio_updater_set_app(&updater, "app", "api.kii.com");
    tio_updater_set_http_buff(&updater, buff, sizeof(buff));
    tio_updater_set_system(&updater, test_callbacks::delay_only_system());
    test_http_script::HttpScript http;
    http.attach(&updater._kii);
    http.responses = { "HTTP/1.1 abc OK\r\n\r\n" };
    CHECK( tio_updater_onboard(&updater, "vid", "pass", NULL, NULL, NULL, NULL) ==
            TIO_ERR_INVALID_RESPONSE );
}
