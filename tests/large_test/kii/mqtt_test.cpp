// The MQTT push task against Kii Cloud's broker: it connects, subscribes,
// receives what the thing sends to its own topic and straight to itself, stays
// connected while idle
// across receive timeouts and keep-alive pings, and reconnects after losing
// the connection. With a session, a token the server refuses is renewed.
//
// The MQTT connection goes through the samples' socket callbacks, the Linux
// sample's or the win32 sample's, so this runs them against the broker too.
//
// A kii_t is not thread-safe, and the push task makes HTTP requests of its own
// through it. So once the task is running, every request this test makes is
// made on the task's thread, by the continue callback, which the task calls
// between its steps, and only while it is ready to receive. tio does the
// same: it posts command results from the push callback.

#include "catch_amalgamated.hpp"
#include <kii.h>
#include <kmqtt.h>
#include "large_test.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <functional>
#include <mutex>
#include <string>
#include <vector>
#include <string.h>

namespace {

// Seconds. Short, so that the task goes through several receive timeouts and
// keep-alive pings in well under a minute: with these it sends a PINGREQ about
// every 8 seconds while idle.
const unsigned int TO_RECV = 3;
const unsigned int TO_SEND = 10;
const uint32_t KEEP_ALIVE = 10;

struct MqttTest {
    ebisu::ltest::platform_socket_t sock;
    // What kii is given: the sample's socket, through the callbacks below.
    struct SocketLink {
        ebisu_socket_t base;
        MqttTest* t;
    } socket;
    // kmqtt on socket, the push task's MQTT client.
    kmqtt_t kmqtt;
    ebisu::ltest::ThreadSystem system;
    ebisu::ltest::thread task;

    ebisu::ltest::mutex mutex;
    ebisu::ltest::condition_variable changed;
    // Guarded by mutex.
    // The task's states, each time it entered one other than the last.
    std::vector<kii_mqtt_task_state_t> states;
    std::vector<std::string> received;
    // Run on the task's thread, then cleared.
    std::function<void()> step;
    int steps_done = 0;
    // What the last kii_send_push_message() on the task's thread returned.
    kii_code_t send_res = KII_ERR_FAIL;
    int send_status = 0;
    bool stop = false;
    bool exited = false;
    kii_mqtt_task_info_t exit_info;

    std::atomic<int> connects{0};
    std::atomic<int> closes{0};
    // PINGREQs sent: kmqtt's wait sends them, in KII_MQTT_ST_RECV_READY.
    std::atomic<int> pingreqs{0};
    // Makes the next receive fail as a lost connection does.
    std::atomic<bool> fail_next_recv{false};
    // On the task's thread only: whether the last receive was made to fail.
    bool recv_made_to_fail = false;

    int count(kii_mqtt_task_state_t state) {
        return (int)std::count(states.begin(), states.end(), state);
    }

    // Whether the task has been ready to receive since it last reconnected.
    bool ready_after_reconnect() {
        auto reconnect = std::find(states.rbegin(), states.rend(), KII_MQTT_ST_RECONNECT);
        return reconnect != states.rend() &&
            std::find(states.rbegin(), reconnect, KII_MQTT_ST_RECV_READY) != reconnect;
    }
};

MqttTest* test_of(ebisu_socket_t* self)
{
    return ((MqttTest::SocketLink*)self)->t;
}

ebisu_sock_code_t cb_connect(ebisu_socket_t* self, const char* host, uint16_t port)
{
    MqttTest* t = test_of(self);
    ++t->connects;
    return t->sock.base.ops->connect(&t->sock.base, host, port);
}

ebisu_sock_code_t cb_send(ebisu_socket_t* self, const char* buffer, size_t length,
        size_t* out_sent_length)
{
    MqttTest* t = test_of(self);
    // Each packet is sent from its start.
    if (length > 0 && (unsigned char)buffer[0] == 0xc0) {
        ++t->pingreqs;
    }
    return t->sock.base.ops->send(&t->sock.base, buffer, length, out_sent_length);
}

ebisu_sock_code_t cb_recv(ebisu_socket_t* self, char* buffer, size_t length_to_read,
        size_t* out_actual_length)
{
    MqttTest* t = test_of(self);
    t->recv_made_to_fail = t->fail_next_recv.exchange(false);
    if (t->recv_made_to_fail) {
        *out_actual_length = 0;
        return EBISU_SOCK_FAIL;
    }
    return t->sock.base.ops->recv(&t->sock.base, buffer, length_to_read, out_actual_length);
}

bool cb_recv_timed_out(ebisu_socket_t* self)
{
    MqttTest* t = test_of(self);
    if (t->recv_made_to_fail) {
        return false;
    }
    return t->sock.base.ops->recv_timed_out(&t->sock.base);
}

ebisu_sock_code_t cb_close(ebisu_socket_t* self)
{
    MqttTest* t = test_of(self);
    ++t->closes;
    return t->sock.base.ops->close(&t->sock.base);
}

bool cb_continue(void* task_info, void* userdata)
{
    MqttTest* t = (MqttTest*)userdata;
    kii_mqtt_task_state_t state = ((kii_mqtt_task_info_t*)task_info)->task_state;
    std::function<void()> step;
    {
        std::lock_guard<ebisu::ltest::mutex> lock(t->mutex);
        if (t->states.empty() || t->states.back() != state) {
            t->states.push_back(state);
            t->changed.notify_all();
        }
        if (t->stop) {
            return false;
        }
        if (state == KII_MQTT_ST_RECV_READY) {
            step.swap(t->step);
        }
    }
    if (step) {
        step();
        std::lock_guard<ebisu::ltest::mutex> lock(t->mutex);
        ++t->steps_done;
        t->changed.notify_all();
    }
    return true;
}

void cb_exit(void* task_info, void* userdata)
{
    MqttTest* t = (MqttTest*)userdata;
    std::lock_guard<ebisu::ltest::mutex> lock(t->mutex);
    t->exit_info = *(kii_mqtt_task_info_t*)task_info;
    t->exited = true;
    t->changed.notify_all();
}

void cb_push(const kii_mqtt_message_t* message, void* userdata)
{
    MqttTest* t = (MqttTest*)userdata;
    std::lock_guard<ebisu::ltest::mutex> lock(t->mutex);
    t->received.push_back(std::string(message->payload, message->payload_length));
    t->changed.notify_all();
}

// Waits up to seconds for done(), called with the mutex held.
bool wait_for(MqttTest& t, int seconds, std::function<bool()> done)
{
    std::unique_lock<ebisu::ltest::mutex> lock(t.mutex);
    return t.changed.wait_for(lock, std::chrono::seconds(seconds), done);
}

// Runs step on the task's thread the next time it is ready to receive, and
// waits for it to have run. A step that has not started when this gives up is
// dropped, so it never runs after the test has moved on; step must only refer
// to what outlives the task.
bool run_on_task(MqttTest& t, std::function<void()> step)
{
    int done_before;
    {
        std::lock_guard<ebisu::ltest::mutex> lock(t.mutex);
        t.step = step;
        done_before = t.steps_done;
    }
    wait_for(t, 60, [&t, done_before] {
        return t.steps_done > done_before || t.exited;
    });
    std::lock_guard<ebisu::ltest::mutex> lock(t.mutex);
    t.step = nullptr;
    return t.steps_done > done_before;
}

bool received(MqttTest& t, const std::string& nonce)
{
    return wait_for(t, 30, [&t, &nonce] {
        for (const std::string& message : t.received) {
            if (message.find(nonce) != std::string::npos) {
                return true;
            }
        }
        return false;
    });
}

// Stops the task and waits for it to end, whichever way the test leaves, so
// that it never outlives what it uses.
struct StopTask {
    MqttTest& t;
    ~StopTask() {
        {
            std::lock_guard<ebisu::ltest::mutex> lock(t.mutex);
            t.stop = true;
        }
        if (t.task.joinable()) {
            t.task.join();
        }
    }
};

// Has kii run the push task with t's callbacks and the broker's sockets.
void set_up_task(kii_t* kii, MqttTest& t, char* mqtt_buff, size_t mqtt_buff_size)
{
    ebisu::ltest::init_platform_socket(&t.sock, TO_RECV, TO_SEND);
    ebisu::ltest::set_platform_socket_clock(&t.sock, ebisu::ltest::test_clock());
    static const ebisu_socket_ops_t socket_ops = {
        cb_connect, cb_send, cb_recv, cb_close, cb_recv_timed_out
    };
    t.socket.base.ops = &socket_ops;
    t.socket.t = &t;
    t.system.keep = [&t](ebisu::ltest::thread task) { t.task = std::move(task); };
    kmqtt_init(&t.kmqtt);
    kmqtt_set_socket(&t.kmqtt, &t.socket.base, TO_RECV);
    kmqtt_set_buff(&t.kmqtt, mqtt_buff, mqtt_buff_size);
    kmqtt_set_system(&t.kmqtt, t.system.get());
    kii_set_mqtt(kii, &t.kmqtt.base);
    kii_set_system(kii, t.system.get());
    kii_set_cb_task_continue(kii, cb_continue, &t);
    kii_set_cb_task_exit(kii, cb_exit, &t);
}

#ifndef EBISU_NO_SESSION
// A token the server doesn't know, which it treats as it does an expired one.
const char UNKNOWN_TOKEN[] = "ltest-unknown-token";

// Has the session hold its author with an access token the server refuses.
void spoil(kii_session_t* session)
{
    kii_author_t author;
    kii_session_get_author(session, &author);
    strcpy(author.access_token, UNKNOWN_TOKEN);
    kii_session_set_author(session, &author);
}

// Whether the session still holds the token spoil() gave it. Compared here
// rather than in an assertion, which would print the token, into logs that are
// public.
bool spoiled(kii_session_t* session)
{
    kii_author_t author;
    kii_session_get_author(session, &author);
    return strcmp(author.access_token, UNKNOWN_TOKEN) == 0;
}
#endif

}

TEST_CASE("MQTT push from the broker")
{
    // To Avoid 429 Too Many Requests
    ebisu::ltest::sleep_for(std::chrono::milliseconds(200));
    const size_t buff_size = 4096;
    char buff[buff_size];
    char mqtt_buff[2048];
    kii_t kii;
    ebisu::ltest::ssl::SSLData http_ssl_ctx;
    kiiltest::init(&kii, buff, buff_size, &http_ssl_ctx);

    MqttTest t;
    set_up_task(&kii, t, mqtt_buff, sizeof(mqtt_buff));

    // A thing of its own, so that no other run, such as the other CI cell's,
    // receives what this one sends.
    std::string vid = "ltest_mqtt_" + std::to_string(kiiltest::current_time());
    REQUIRE( kii_ti_onboard(&kii, vid.c_str(), "1234", NULL, NULL, NULL, NULL) == KII_ERR_OK );
    const std::string thing_id = kiiltest::author(&kii).author_id;

    std::string topic_name = "mqtt-" + std::to_string(kiiltest::current_time());
    kii_topic_t topic;
    topic.scope = KII_SCOPE_THING;
    topic.scope_id = thing_id.c_str();
    topic.topic_name = topic_name.c_str();
    REQUIRE( kii_put_topic(&kii, &topic) == KII_ERR_OK );
    REQUIRE( kii_get_resp_status(&kii) == 204 );
    REQUIRE( kii_subscribe_topic(&kii, &topic) == KII_ERR_OK );
    REQUIRE( kii_get_resp_status(&kii) == 204 );

    // Sends a message carrying nonce on the task's thread: to the topic, or,
    // with to_thing, straight to the thing, the only one its own token may
    // send to.
    auto send = [&kii, &thing_id, &topic, &t](const std::string& nonce, bool to_thing) {
        std::string message = "{\"data\":{\"nonce\":\"" + nonce + "\"},\"mqtt\":{\"enabled\":true}}";
        REQUIRE( run_on_task(t, [&kii, &thing_id, &topic, &t, message, to_thing] {
            kii_code_t res = to_thing ?
                kii_send_push_message_to_thing(&kii, thing_id.c_str(), message.c_str()) :
                kii_send_push_message(&kii, &topic, message.c_str());
            int status = kii_get_resp_status(&kii);
            std::lock_guard<ebisu::ltest::mutex> lock(t.mutex);
            t.send_res = res;
            t.send_status = status;
        }) );
        std::lock_guard<ebisu::ltest::mutex> lock(t.mutex);
        INFO( "status " << t.send_status );
        REQUIRE( t.send_res == KII_ERR_OK );
    };
    const std::string run_id = std::to_string(kiiltest::current_time());

    kii_set_cb_mqtt_message(&kii, cb_push, &t);
    REQUIRE( kii_start_push_task(&kii, KEEP_ALIVE) == KII_ERR_OK );
    StopTask stop_task{t};

    // It connects with the endpoint onboarding returned, and subscribes:
    // onboarding installed push, so the task neither installs it nor fetches
    // the endpoint.
    REQUIRE( wait_for(t, 120, [&t] {
        return t.count(KII_MQTT_ST_RECV_READY) > 0 || t.exited;
    }) );
    {
        std::lock_guard<ebisu::ltest::mutex> lock(t.mutex);
        REQUIRE_FALSE( t.exited );
        CHECK( t.count(KII_MQTT_ST_INSTALL_PUSH) == 0 );
        CHECK( t.count(KII_MQTT_ST_GET_ENDPOINT) == 0 );
    }
    CHECK( t.connects.load() == 1 );

    send("first-" + run_id, false);
    REQUIRE( received(t, "first-" + run_id) );

    // Straight to the thing, without the topic.
    send("direct-" + run_id, true);
    REQUIRE( received(t, "direct-" + run_id) );

    // Idle across several receive timeouts and keep-alive intervals. A timeout
    // taken for a lost connection, or a PINGREQ whose PINGRESP was not read,
    // would reconnect.
    ebisu::ltest::sleep_for(std::chrono::seconds(25));
    send("idle-" + run_id, false);
    REQUIRE( received(t, "idle-" + run_id) );
    {
        std::lock_guard<ebisu::ltest::mutex> lock(t.mutex);
        CHECK( t.pingreqs.load() >= 2 );
        CHECK( t.count(KII_MQTT_ST_RECONNECT) == 0 );
    }
    CHECK( t.connects.load() == 1 );

    // A receive that fails, as on a lost connection, reconnects, and the
    // task subscribes again. Ready again means after the reconnect: a PINGREQ
    // goes back to ready too.
    REQUIRE( run_on_task(t, [&t] { t.fail_next_recv = true; }) );
    REQUIRE( wait_for(t, 60, [&t] {
        return t.ready_after_reconnect() || t.exited;
    }) );
    {
        std::lock_guard<ebisu::ltest::mutex> lock(t.mutex);
        REQUIRE_FALSE( t.exited );
    }
    CHECK( t.connects.load() == 2 );
    {
        std::lock_guard<ebisu::ltest::mutex> lock(t.mutex);
        CHECK( t.count(KII_MQTT_ST_GET_ENDPOINT) == 0 );
    }
    send("reconnected-" + run_id, false);
    REQUIRE( received(t, "reconnected-" + run_id) );

    // Asked to stop, it ends within a receive timeout, and closes the
    // connection it has open: each of the two has been closed.
    {
        std::lock_guard<ebisu::ltest::mutex> lock(t.mutex);
        t.stop = true;
    }
    REQUIRE( wait_for(t, TO_RECV * 3 + 10, [&t] { return t.exited; }) );
    t.task.join();
    {
        std::lock_guard<ebisu::ltest::mutex> lock(t.mutex);
        CHECK( t.exit_info.task_state == KII_MQTT_ST_DISCONTINUED );
        CHECK( t.exit_info.error == KII_MQTT_ERR_OK );
    }
    CHECK( t.closes.load() == 2 );

    // The task has ended, so the kii_t is this thread's again.
    CHECK( kii_delete_topic(&kii, &topic) == KII_ERR_OK );
}

// Built with -DEBISU_SESSION=OFF, kii has no sessions to renew a token with.
#ifndef EBISU_NO_SESSION
TEST_CASE("The MQTT task renews a token the server refuses")
{
    // To Avoid 429 Too Many Requests
    ebisu::ltest::sleep_for(std::chrono::milliseconds(200));
    const size_t buff_size = 4096;
    char buff[buff_size];
    char mqtt_buff[2048];
    kii_t kii;
    ebisu::ltest::ssl::SSLData http_ssl_ctx;
    kiiltest::init(&kii, buff, buff_size, &http_ssl_ctx);

    MqttTest t;
    set_up_task(&kii, t, mqtt_buff, sizeof(mqtt_buff));

    // The session is used by the task and by the test's thread.
    ebisu::ltest::MutexLock session_lock;
    kii_session_t session;
    kii_session_init(&session);
    kii_session_set_lock(&session, session_lock.get());
    kii_session_set_system(&session, t.system.get());
    const std::string vid = "ltest_mqtt_session_" + std::to_string(kiiltest::current_time());
    kii_session_set_password(&session, vid.c_str(), "1234");
    REQUIRE( kii_set_session(&kii, &session) == KII_ERR_OK );
    REQUIRE( kii_ti_onboard(&kii, vid.c_str(), "1234", NULL, NULL, NULL, NULL) == KII_ERR_OK );
    const std::string thing_id = kiiltest::author(&kii).author_id;

    // The task starts with a token the server refuses. Whatever it asks of
    // the server on its way to connecting, the session renews the token for,
    // by onboarding again, and the task connects and subscribes.
    spoil(&session);
    kii_set_cb_mqtt_message(&kii, cb_push, &t);
    REQUIRE( kii_start_push_task(&kii, KEEP_ALIVE) == KII_ERR_OK );
    StopTask stop_task{t};
    REQUIRE( wait_for(t, 120, [&t] {
        return t.count(KII_MQTT_ST_RECV_READY) > 0 || t.exited;
    }) );
    {
        std::lock_guard<ebisu::ltest::mutex> lock(t.mutex);
        REQUIRE_FALSE( t.exited );
    }

    // A push message sent with a refused token is sent again once the session
    // has onboarded again, and arrives.
    spoil(&session);
    const std::string nonce = "renewed-" + std::to_string(kiiltest::current_time());
    const std::string message = "{\"data\":{\"nonce\":\"" + nonce + "\"},\"mqtt\":{\"enabled\":true}}";
    REQUIRE( run_on_task(t, [&kii, &t, &thing_id, &message] {
        kii_code_t res = kii_send_push_message_to_thing(&kii, thing_id.c_str(), message.c_str());
        int status = kii_get_resp_status(&kii);
        std::lock_guard<ebisu::ltest::mutex> lock(t.mutex);
        t.send_res = res;
        t.send_status = status;
    }) );
    {
        std::lock_guard<ebisu::ltest::mutex> lock(t.mutex);
        INFO( "status " << t.send_status );
        REQUIRE( t.send_res == KII_ERR_OK );
    }
    REQUIRE( received(t, nonce) );
    CHECK_FALSE( spoiled(&session) );
    CHECK( t.connects.load() == 1 );
}
#endif

// With QoS 1 and a session the broker keeps, a message sent at QoS 1 while the
// task is stopped arrives once it is started again. One that arrived while it
// ran was acknowledged, so it isn't sent again.
TEST_CASE("QoS 1 messages sent while the task is away arrive when it is back")
{
    // To Avoid 429 Too Many Requests
    ebisu::ltest::sleep_for(std::chrono::milliseconds(200));
    const size_t buff_size = 4096;
    char buff[buff_size];
    char mqtt_buff[2048];
    kii_t kii;
    ebisu::ltest::ssl::SSLData http_ssl_ctx;
    kiiltest::init(&kii, buff, buff_size, &http_ssl_ctx);

    MqttTest t;
    set_up_task(&kii, t, mqtt_buff, sizeof(mqtt_buff));
    kii_set_mqtt_qos(&kii, KII_MQTT_QOS_1);
    kii_set_mqtt_clean_session(&kii, false);

    const std::string vid = "ltest_mqtt_qos1_" + std::to_string(kiiltest::current_time());
    REQUIRE( kii_ti_onboard(&kii, vid.c_str(), "1234", NULL, NULL, NULL, NULL) == KII_ERR_OK );
    const std::string thing_id = kiiltest::author(&kii).author_id;
    const std::string run_id = std::to_string(kiiltest::current_time());
    // Sent at QoS 1.
    auto message = [](const std::string& nonce) {
        return "{\"data\":{\"nonce\":\"" + nonce + "\"},\"mqtt\":{\"enabled\":true,\"qos\":1}}";
    };

    kii_set_cb_mqtt_message(&kii, cb_push, &t);
    REQUIRE( kii_start_push_task(&kii, KEEP_ALIVE) == KII_ERR_OK );
    StopTask stop_task{t};
    REQUIRE( wait_for(t, 120, [&t] {
        return t.count(KII_MQTT_ST_RECV_READY) > 0 || t.exited;
    }) );
    {
        std::lock_guard<ebisu::ltest::mutex> lock(t.mutex);
        REQUIRE_FALSE( t.exited );
    }

    const std::string present = message("present-" + run_id);
    REQUIRE( run_on_task(t, [&kii, &t, &thing_id, &present] {
        kii_code_t res = kii_send_push_message_to_thing(&kii, thing_id.c_str(), present.c_str());
        int status = kii_get_resp_status(&kii);
        std::lock_guard<ebisu::ltest::mutex> lock(t.mutex);
        t.send_res = res;
        t.send_status = status;
    }) );
    {
        std::lock_guard<ebisu::ltest::mutex> lock(t.mutex);
        INFO( "status " << t.send_status );
        REQUIRE( t.send_res == KII_ERR_OK );
    }
    REQUIRE( received(t, "present-" + run_id) );

    // Stopped, so the kii_t is this thread's again.
    {
        std::lock_guard<ebisu::ltest::mutex> lock(t.mutex);
        t.stop = true;
    }
    REQUIRE( wait_for(t, TO_RECV * 3 + 10, [&t] { return t.exited; }) );
    t.task.join();
    // Long enough for the broker to have seen the connection end.
    ebisu::ltest::sleep_for(std::chrono::seconds(2));
    const std::string away = message("away-" + run_id);
    {
        kii_code_t res = kii_send_push_message_to_thing(&kii, thing_id.c_str(), away.c_str());
        INFO( "status " << kii_get_resp_status(&kii) );
        REQUIRE( res == KII_ERR_OK );
    }

    {
        std::lock_guard<ebisu::ltest::mutex> lock(t.mutex);
        t.stop = false;
        t.exited = false;
        t.states.clear();
        t.received.clear();
    }
    REQUIRE( kii_start_push_task(&kii, KEEP_ALIVE) == KII_ERR_OK );
    REQUIRE( received(t, "away-" + run_id) );
    // Time for anything else the broker kept to arrive.
    ebisu::ltest::sleep_for(std::chrono::seconds(5));
    {
        std::lock_guard<ebisu::ltest::mutex> lock(t.mutex);
        REQUIRE_FALSE( t.exited );
        for (const std::string& m : t.received) {
            CHECK( m.find("present-" + run_id) == std::string::npos );
        }
    }
}
