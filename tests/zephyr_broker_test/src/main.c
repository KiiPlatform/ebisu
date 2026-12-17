/* The Zephyr port's MQTT client, ebisu_zephyr_mqtt_t, against the broker
   tests' Mosquitto broker, over TLS and plain TCP, as ../CMakeLists.txt
   says. Each check
   that fails says "TEST FAILED", and the run "TESTS PASSED" once all pass,
   which ../../samples/qemu_sample.py's tests wait for. */
#include <ebisu_server_clock.h>
#include <ebisu_zephyr.h>
#include <ebisu_zephyr_mqtt.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#if defined(CONFIG_BROKER_TEST_TIME_OF_DAY)
#include <zephyr/posix/time.h>
#endif

#include <string.h>

#include "broker_test_config.h"

LOG_MODULE_REGISTER(broker_test, LOG_LEVEL_INF);

/* The host, as QEMU's user networking has it, where with_broker.py has the
   broker listen on 127.0.0.1: its certificate is for this address too. */
#define BROKER_HOST "10.0.2.2"
/* A port of the host's that nothing listens on. */
#define CLOSED_PORT 1

/* The CAs, PEM, which mbedTLS takes with a NUL after it. */
static const unsigned char broker_ca[] = {
#include "broker_ca.pem.inc"
    0x00
};
static const unsigned char other_ca[] = {
#include "other_ca.pem.inc"
    0x00
};

/* The SHA-256 of the broker's certificate. */
static const unsigned char broker_pin[] = BROKER_PIN;

static ebisu_zephyr_tls_t tls;
static ebisu_zephyr_tls_t other_tls;
#if !defined(CONFIG_BROKER_TEST_TIME_OF_DAY)
static ebisu_zephyr_system_t test_system;
static ebisu_server_clock_t test_clock;
#endif
static ebisu_zephyr_mqtt_t mqtt;
static uint8_t rx[512];
static uint8_t tx[1024];
/* Receiving, sending and connecting, which can take a while with Zephyr 3.7's
   and 4.2's e1000 drivers, which QEMU drops frames to while they wait for the
   receiver's overrun. A TLS connect's bound is prj.conf's
   CONFIG_NET_SOCKETS_CONNECT_TIMEOUT, the same. */
#define TIMEOUT_SEC 15
/* Less than the large message's payload. */
static char message[256];

/* What the handler was given. */
static int received;
static char last_topic[64];
static char last_payload[64];
static uint8_t last_qos;
static uint16_t last_packet_id;
static int acked;
static uint16_t acked_id;
static int dropped;
static size_t dropped_length;

static void on_message(const ebisu_mqtt_message_t* m, void* userdata)
{
    (void)userdata;
    LOG_INF("message on %s: %u bytes, QoS %u", m->topic, (unsigned int)m->payload_length,
            (unsigned int)m->qos);
    received++;
    snprintk(last_topic, sizeof(last_topic), "%.*s", (int)m->topic_length, m->topic);
    snprintk(last_payload, sizeof(last_payload), "%.*s", (int)m->payload_length, m->payload);
    last_qos = m->qos;
    last_packet_id = m->packet_id;
}

static void on_puback(uint16_t packet_id, void* userdata)
{
    (void)userdata;
    acked++;
    acked_id = packet_id;
}

static void on_dropped(size_t length, void* userdata)
{
    (void)userdata;
    dropped++;
    dropped_length = length;
}

static const ebisu_mqtt_handler_t handler = { on_message, on_puback, on_dropped, NULL };

#define CHECK(c) \
    do { \
        if (!(c)) { \
            LOG_ERR("TEST FAILED at line %d: %s", __LINE__, #c); \
            return false; \
        } \
    } while (0)

static ebisu_mqtt_connect_t connection(const char* password, uint16_t port, bool use_tls)
{
    ebisu_mqtt_connect_t c;
    memset(&c, 0, sizeof(c));
    c.host = BROKER_HOST;
    c.port = port;
    c.tls = use_tls;
    c.version = EBISU_MQTT_VERSION_3_1_1;
    c.client_id = "ebisu-zephyr-broker-test";
    c.username = BROKER_USERNAME;
    c.password = password;
    c.keep_alive_sec = 4;
    c.clean_session = true;
    return c;
}

/* Waits until the handler has been given what is counted, as many times as
   asked for, for up to 20 seconds. */
static bool wait_for(const int* count, int at_least)
{
    ebisu_mqtt_t* c = &mqtt.base;
    ebisu_mqtt_status_t st;
    for (int i = 0; i < 20 && *count < at_least; i++) {
        ebisu_mqtt_code_t r = c->ops->wait(c, 1000, &handler, &st);
        CHECK(r == EBISU_MQTT_OK);
    }
    CHECK(*count >= at_least);
    return true;
}

static bool set_up_tls(ebisu_zephyr_tls_t* config, const unsigned char* ca, size_t ca_size)
{
    ebisu_tls_options_t options;
    int error = 0;
    ebisu_tls_options_init(&options);
    options.ca = ca;
    options.ca_size = ca_size;
    options.logger = ebisu_zephyr_logger();
    CHECK(ebisu_zephyr_tls_init_options(config, &options, &error));
    return true;
}

/* Plain TCP, of no TLS: refused the wrong password, then a session. */
static bool test_plain(void)
{
    ebisu_mqtt_t* c = &mqtt.base;
    ebisu_mqtt_status_t st;
    ebisu_mqtt_code_t r;

    ebisu_mqtt_connect_t wrong = connection("not the password", BROKER_PLAIN_PORT, false);
    r = c->ops->connect(c, &wrong, &st);
    LOG_INF("plain TCP, the wrong password: %d, CONNACK %d", r, st.connack);
    CHECK(r == EBISU_MQTT_ERR_REFUSED);
    CHECK(st.connack == 4 || st.connack == 5);
    c->ops->disconnect(c);

    ebisu_mqtt_connect_t plain = connection(BROKER_PASSWORD, BROKER_PLAIN_PORT, false);
    r = c->ops->connect(c, &plain, &st);
    LOG_INF("plain TCP: %d, CONNACK %d", r, st.connack);
    CHECK(r == EBISU_MQTT_OK);
    CHECK(st.connack == 0);

    ebisu_mqtt_subscription_t subscription = { "ebisu/zephyr/plain", 1 };
    uint8_t granted = 9;
    r = c->ops->subscribe(c, &subscription, 1, &handler, &granted, &st);
    CHECK(r == EBISU_MQTT_OK);
    CHECK(granted == 1);

    uint16_t id = 0;
    ebisu_mqtt_message_t m = { "ebisu/zephyr/plain", 18, "plain", 5, 1, false, false, 0 };
    r = c->ops->publish(c, &m, &id, &st);
    CHECK(r == EBISU_MQTT_OK);
    CHECK(id != 0);
    if (!wait_for(&received, 1) || !wait_for(&acked, 1)) {
        return false;
    }
    CHECK(acked_id == id);
    CHECK(strcmp(last_topic, "ebisu/zephyr/plain") == 0);
    CHECK(strcmp(last_payload, "plain") == 0);
    CHECK(last_qos == 1);
    c->ops->disconnect(c);

    /* For the TLS session's, which count from none. */
    received = 0;
    acked = 0;
    return true;
}

/* The certificates' dates, which a connection is refused without a time to
   check them at, as Kconfig says: then the time is set. */
static bool test_dates(void)
{
    ebisu_mqtt_t* c = &mqtt.base;
    ebisu_mqtt_status_t st;
    ebisu_mqtt_connect_t good = connection(BROKER_PASSWORD, BROKER_PORT, true);
    ebisu_mqtt_code_t r = c->ops->connect(c, &good, &st);
#if defined(CONFIG_BROKER_TEST_TIME_OF_DAY)
    /* With no time set, mbedTLS takes it for 1970, before the broker's
       certificate is valid: a handshake that fails, as Zephyr's TLS sockets
       say it before 4.2. */
    LOG_INF("no time set: %d, socket error %d, detail %ld", r, st.sock_error,
            st.sock_error_detail);
    CHECK(r == EBISU_MQTT_ERR_CONNECT);
    CHECK(st.sock_error == EBISU_SOCK_ERROR_TLS);
    c->ops->disconnect(c);
    struct timespec now = { .tv_sec = BUILD_TIME, .tv_nsec = 0 };
    CHECK(clock_settime(CLOCK_REALTIME, &now) == 0);
#else
    /* Neither a clock nor a time of day: refused before it connects. */
    LOG_INF("no clock: %d, socket error %d, detail %ld", r, st.sock_error,
            st.sock_error_detail);
    CHECK(r == EBISU_MQTT_ERR_CONNECT);
    CHECK(st.sock_error == EBISU_SOCK_ERROR_TLS && st.sock_error_detail == 0);
    c->ops->disconnect(c);
    /* A clock that knows only that it isn't earlier than the build. */
    ebisu_zephyr_system_init(&test_system, 4096, 5);
    ebisu_server_clock_init(&test_clock, &test_system.base);
    ebisu_server_clock_set_floor(&test_clock, BUILD_TIME);
    CHECK(ebisu_zephyr_tls_set_clock(&tls, &test_clock.base));
    CHECK(ebisu_zephyr_tls_set_clock(&other_tls, &test_clock.base));
#endif
    return true;
}

/* What can't connect. */
static bool test_refused(void)
{
    ebisu_mqtt_t* c = &mqtt.base;
    ebisu_mqtt_status_t st;
    ebisu_mqtt_code_t r;

    /* A port nothing listens on, over plain TCP. */
    ebisu_mqtt_connect_t closed = connection(BROKER_PASSWORD, CLOSED_PORT, false);
    r = c->ops->connect(c, &closed, &st);
    LOG_INF("a closed port: %d, socket error %d, detail %ld", r, st.sock_error, st.sock_error_detail);
    CHECK(r == EBISU_MQTT_ERR_CONNECT);
    CHECK(st.sock_error == EBISU_SOCK_ERROR_CONNECT);
    c->ops->disconnect(c);

    /* The broker's certificate, of a CA the configuration doesn't have: the
       verify callback refuses it, where the configuration has one, and the
       handshake fails otherwise. */
    ebisu_zephyr_mqtt_t other;
    ebisu_zephyr_mqtt_init(&other, &other_tls, rx, sizeof(rx), tx, sizeof(tx), message,
            sizeof(message));
    ebisu_zephyr_mqtt_set_timeouts(&other, TIMEOUT_SEC, TIMEOUT_SEC, TIMEOUT_SEC);
    ebisu_zephyr_mqtt_set_logger(&other, ebisu_zephyr_logger());
    ebisu_mqtt_connect_t good = connection(BROKER_PASSWORD, BROKER_PORT, true);
    r = other.base.ops->connect(&other.base, &good, &st);
    LOG_INF("another CA: %d, socket error %d, detail %ld", r, st.sock_error, st.sock_error_detail);
    CHECK(r == EBISU_MQTT_ERR_CONNECT);
    CHECK(st.sock_error == EBISU_SOCK_ERROR_VERIFY || st.sock_error == EBISU_SOCK_ERROR_TLS);
    other.base.ops->disconnect(&other.base);

    /* A pin, which Zephyr's TLS sockets take from 4.2 on, with the verify
       callback, in place of the CA: the broker's certificate pinned is taken
       from a configuration of another CA, and another pinned is refused with
       the broker's CA. Before, a pin is refused. */
    unsigned char wrong_pin[sizeof(broker_pin)];
    memcpy(wrong_pin, broker_pin, sizeof(wrong_pin));
    wrong_pin[0] ^= 0x01;
#if EBISU_ZEPHYR_TLS_VERIFY_CALLBACK
    CHECK(ebisu_zephyr_tls_set_verify(&other_tls, EBISU_TLS_VERIFY_PIN, broker_pin));
    r = other.base.ops->connect(&other.base, &good, &st);
    LOG_INF("another CA, the broker's certificate pinned: %d", r);
    CHECK(r == EBISU_MQTT_OK);
    CHECK(st.connack == 0);
    other.base.ops->disconnect(&other.base);
    CHECK(ebisu_zephyr_tls_set_verify(&other_tls, EBISU_TLS_VERIFY_FULL, NULL));

    CHECK(ebisu_zephyr_tls_set_verify(&tls, EBISU_TLS_VERIFY_PIN, wrong_pin));
    r = c->ops->connect(c, &good, &st);
    LOG_INF("another certificate pinned: %d, socket error %d, detail %ld", r, st.sock_error,
            st.sock_error_detail);
    CHECK(r == EBISU_MQTT_ERR_CONNECT);
    CHECK(st.sock_error == EBISU_SOCK_ERROR_VERIFY);
    c->ops->disconnect(c);
    CHECK(ebisu_zephyr_tls_set_verify(&tls, EBISU_TLS_VERIFY_FULL, NULL));
#else
    CHECK(!ebisu_zephyr_tls_set_verify(&tls, EBISU_TLS_VERIFY_PIN, broker_pin));
    CHECK(!ebisu_zephyr_tls_set_verify(&tls, EBISU_TLS_VERIFY_PIN, wrong_pin));
#endif

    /* The wrong password: CONNACK's 4, bad user name or password, or 5, not
       authorized, as Mosquitto says it. */
    ebisu_mqtt_connect_t wrong = connection("not the password", BROKER_PORT, true);
    r = c->ops->connect(c, &wrong, &st);
    LOG_INF("the wrong password: %d, CONNACK %d", r, st.connack);
    CHECK(r == EBISU_MQTT_ERR_REFUSED);
    CHECK(st.connack == 4 || st.connack == 5);
    c->ops->disconnect(c);
    return true;
}

/* Subscribing, publishing and receiving, a message too large dropped, and
   the keep-alive. */
static bool test_session(void)
{
    ebisu_mqtt_t* c = &mqtt.base;
    ebisu_mqtt_status_t st;
    ebisu_mqtt_code_t r;
    uint16_t id = 0;

    ebisu_mqtt_message_t will = { "ebisu/zephyr/will", 17, "gone", 4, 0, false, false, 0 };
    ebisu_mqtt_connect_t good = connection(BROKER_PASSWORD, BROKER_PORT, true);
    good.will = &will;
    r = c->ops->connect(c, &good, &st);
    LOG_INF("connect: %d, CONNACK %d", r, st.connack);
    CHECK(r == EBISU_MQTT_OK);
    CHECK(st.connack == 0);

    /* The broker refuses subscriptions under ebisu/+/refused, with 0x80. */
    ebisu_mqtt_subscription_t subscriptions[] = {
        { "ebisu/zephyr/q1/#", 1 },
        { "ebisu/zephyr/q0", 0 },
        { "ebisu/zephyr/refused/x", 0 },
    };
    uint8_t granted[3] = { 9, 9, 9 };
    r = c->ops->subscribe(c, subscriptions, 3, &handler, granted, &st);
    LOG_INF("subscribe: %d, granted %u %u %u", r, granted[0], granted[1], granted[2]);
    CHECK(r == EBISU_MQTT_OK);
    CHECK(granted[0] == 1 && granted[1] == 0 && granted[2] == 0x80);

    /* At QoS 1, acknowledged, and received at QoS 1. */
    ebisu_mqtt_message_t q1 = { "ebisu/zephyr/q1/a", 17, "hello", 5, 1, false, false, 0 };
    r = c->ops->publish(c, &q1, &id, &st);
    CHECK(r == EBISU_MQTT_OK);
    CHECK(id != 0);
    if (!wait_for(&received, 1) || !wait_for(&acked, 1)) {
        return false;
    }
    CHECK(acked_id == id);
    CHECK(strcmp(last_topic, "ebisu/zephyr/q1/a") == 0);
    CHECK(strcmp(last_payload, "hello") == 0);
    CHECK(last_qos == 1 && last_packet_id != 0);

    /* At QoS 0, empty. */
    ebisu_mqtt_message_t q0 = { "ebisu/zephyr/q0", 15, "", 0, 0, false, false, 0 };
    r = c->ops->publish(c, &q0, NULL, &st);
    CHECK(r == EBISU_MQTT_OK);
    if (!wait_for(&received, 2)) {
        return false;
    }
    CHECK(strcmp(last_topic, "ebisu/zephyr/q0") == 0);
    CHECK(last_payload[0] == '\0');
    CHECK(last_qos == 0);

    /* Longer than the message buffer: dropped, and the connection goes on. */
    static char large[400];
    memset(large, 'x', sizeof(large));
    ebisu_mqtt_message_t big = { "ebisu/zephyr/q1/large", 21, large, sizeof(large), 1, false,
        false, 0 };
    r = c->ops->publish(c, &big, &id, &st);
    CHECK(r == EBISU_MQTT_OK);
    if (!wait_for(&dropped, 1) || !wait_for(&acked, 2)) {
        return false;
    }
    /* Its length after the fixed header: the topic's length, the topic, the
       packet identifier and the payload. */
    CHECK(dropped_length == 2 + 21 + 2 + sizeof(large));
    CHECK(acked_id == id);
    CHECK(received == 2);

    /* Idle past several keep-alives, which the pings keep open. */
    int64_t until = k_uptime_get() + 15000;
    while (k_uptime_get() < until) {
        r = c->ops->wait(c, 2000, &handler, &st);
        CHECK(r == EBISU_MQTT_OK);
    }
    ebisu_mqtt_message_t after = { "ebisu/zephyr/q1/after", 21, "after", 5, 0, false, false, 0 };
    r = c->ops->publish(c, &after, NULL, &st);
    CHECK(r == EBISU_MQTT_OK);
    if (!wait_for(&received, 3)) {
        return false;
    }
    CHECK(strcmp(last_topic, "ebisu/zephyr/q1/after") == 0);
    c->ops->disconnect(c);

    /* Again, on the same client. */
    r = c->ops->connect(c, &good, &st);
    CHECK(r == EBISU_MQTT_OK);
    CHECK(st.connack == 0 && !st.session_present);
    c->ops->disconnect(c);
    return true;
}

int main(void)
{
    if (!set_up_tls(&tls, broker_ca, sizeof(broker_ca)) ||
            !set_up_tls(&other_tls, other_ca, sizeof(other_ca))) {
        return 0;
    }
    ebisu_zephyr_mqtt_init(&mqtt, &tls, rx, sizeof(rx), tx, sizeof(tx), message,
            sizeof(message));
    ebisu_zephyr_mqtt_set_timeouts(&mqtt, TIMEOUT_SEC, TIMEOUT_SEC, TIMEOUT_SEC);
    ebisu_zephyr_mqtt_set_logger(&mqtt, ebisu_zephyr_logger());
    /* The plain session after the refusals: run before them, Zephyr 3.7 in
       QEMU has its closed-port connect time out, now and then, rather than
       be refused, as ebisu_zephyr.h's known limitation says. Its TCP takes
       the RST; poll() isn't woken for it. */
    if (!test_dates() || !test_refused() || !test_plain() || !test_session()) {
        return 0;
    }
    LOG_INF("TESTS PASSED");
    return 0;
}
