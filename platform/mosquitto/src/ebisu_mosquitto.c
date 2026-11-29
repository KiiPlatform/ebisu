#include "ebisu_mosquitto.h"

#include <ebisu_object.h>

#include <errno.h>
#include <limits.h>
#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>

/* How long connect waits for CONNACK and subscribe for SUBACK, unless set. */
#define DEFAULT_TIMEOUT_MS 30000
/* The longest a turn of libmosquitto's loop lasts, in milliseconds: wait
 * returns after it, and connect and subscribe check their timeouts after
 * each. */
#define TURN_MS 1000
/* The most a string in a packet holds, as its two length bytes say. */
#define STRING_MAX 65535
/* The most MQTT's remaining length says. */
#define REMAINING_LENGTH_MAX 268435455UL

/* What came while no operation had a handler to give it to, as connect's
 * wait for CONNACK may read a message a session kept behind it: given to the
 * next to have one. */
typedef struct _pending_t {
    struct _pending_t* next;
    /* A PUBACK, of mid, or else a message. */
    bool puback;
    int mid;
    char* topic;
    char* payload;
    size_t payload_length;
    uint8_t qos;
    bool retain;
} _pending_t;

static _pending_t* _pending_of(ebisu_mosquitto_mqtt_t* mqtt);

static uint64_t _now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000;
}

static void _status_init(ebisu_mqtt_status_t* status)
{
    status->connack = -1;
    status->session_present = false;
    status->detail = 0;
    status->sock_error = EBISU_SOCK_ERROR_NONE;
    status->sock_error_detail = 0;
    status->waited_ms = 0;
}

static ebisu_mosquitto_mqtt_t* _of(void* obj)
{
    return (ebisu_mosquitto_mqtt_t*)obj;
}

static bool _qos1_pending(const ebisu_mosquitto_mqtt_t* mqtt, int mid)
{
    return mid > 0 && mid <= 0xffff && (mqtt->_qos1[mid / 8] & (1u << (mid % 8))) != 0;
}

static void _qos1_mark(ebisu_mosquitto_mqtt_t* mqtt, int mid, bool pending)
{
    if (mid <= 0 || mid > 0xffff) {
        return;
    }
    if (pending) {
        mqtt->_qos1[mid / 8] = (uint8_t)(mqtt->_qos1[mid / 8] | (1u << (mid % 8)));
    } else {
        mqtt->_qos1[mid / 8] = (uint8_t)(mqtt->_qos1[mid / 8] & ~(1u << (mid % 8)));
    }
}

/* What came with no handler, kept in a list the client holds through the
 * libmosquitto client's userdata. */
static _pending_t** _pending_head(ebisu_mosquitto_mqtt_t* mqtt)
{
    return (_pending_t**)&mqtt->_pending;
}

static void _pending_push(ebisu_mosquitto_mqtt_t* mqtt, _pending_t* p)
{
    _pending_t** at = _pending_head(mqtt);
    while (*at != NULL) {
        at = &(*at)->next;
    }
    *at = p;
}

static void _pending_free(_pending_t* p)
{
    free(p->topic);
    free(p->payload);
    free(p);
}

static void _pending_clear(ebisu_mosquitto_mqtt_t* mqtt)
{
    _pending_t* p = _pending_of(mqtt);
    while (p != NULL) {
        _pending_t* next = p->next;
        _pending_free(p);
        p = next;
    }
    *_pending_head(mqtt) = NULL;
}

static _pending_t* _pending_of(ebisu_mosquitto_mqtt_t* mqtt)
{
    return *_pending_head(mqtt);
}

static void _give_message(const ebisu_mqtt_handler_t* handler, const char* topic,
        const char* payload, size_t payload_length, uint8_t qos, bool retain, int mid)
{
    ebisu_mqtt_message_t m;
    m.topic = topic;
    m.topic_length = strlen(topic);
    m.payload = payload;
    m.payload_length = payload_length;
    m.qos = qos;
    m.retain = retain;
    // libmosquitto doesn't say.
    m.dup = false;
    m.packet_id = qos == 1 ? (uint16_t)mid : 0;
    handler->on_message(&m, handler->userdata);
}

/* Gives the handler what came without one. */
static void _deliver_pending(ebisu_mosquitto_mqtt_t* mqtt, const ebisu_mqtt_handler_t* handler)
{
    _pending_t* p = _pending_of(mqtt);
    *_pending_head(mqtt) = NULL;
    while (p != NULL) {
        _pending_t* next = p->next;
        if (p->puback) {
            handler->on_puback((uint16_t)p->mid, handler->userdata);
        } else {
            _give_message(handler, p->topic, p->payload, p->payload_length, p->qos, p->retain,
                    p->mid);
        }
        _pending_free(p);
        p = next;
    }
}

static void _on_connect(struct mosquitto* mosq, void* obj, int rc, int flags)
{
    (void)mosq;
    ebisu_mosquitto_mqtt_t* mqtt = _of(obj);
    mqtt->_connacked = true;
    mqtt->_connack = rc;
    mqtt->_session_present = (flags & 1) != 0;
}

static void _on_disconnect(struct mosquitto* mosq, void* obj, int rc)
{
    (void)mosq;
    ebisu_mosquitto_mqtt_t* mqtt = _of(obj);
    mqtt->_disconnected = true;
    mqtt->_disconnect_rc = rc;
}

static void _on_subscribe(struct mosquitto* mosq, void* obj, int mid, int qos_count,
        const int* granted)
{
    (void)mosq;
    ebisu_mosquitto_mqtt_t* mqtt = _of(obj);
    if (mid != mqtt->_sub_mid || mqtt->_granted == NULL) {
        return;
    }
    for (int i = 0; i < mqtt->_granted_count; ++i) {
        mqtt->_granted[i] = (uint8_t)(i < qos_count ? granted[i] : 0x80);
    }
    mqtt->_sub_qos_count = qos_count;
    mqtt->_subacked = true;
}

static void _on_publish(struct mosquitto* mosq, void* obj, int mid)
{
    (void)mosq;
    ebisu_mosquitto_mqtt_t* mqtt = _of(obj);
    // Called for a message at QoS 0 once sent, and at QoS 1 once
    // acknowledged: only the second is a PUBACK.
    if (!_qos1_pending(mqtt, mid)) {
        return;
    }
    _qos1_mark(mqtt, mid, false);
    if (mqtt->_handler != NULL) {
        mqtt->_handler->on_puback((uint16_t)mid, mqtt->_handler->userdata);
        return;
    }
    _pending_t* p = calloc(1, sizeof(*p));
    if (p != NULL) {
        p->puback = true;
        p->mid = mid;
        _pending_push(mqtt, p);
    }
}

static void _on_message(struct mosquitto* mosq, void* obj, const struct mosquitto_message* msg)
{
    (void)mosq;
    ebisu_mosquitto_mqtt_t* mqtt = _of(obj);
    const size_t length = msg->payloadlen > 0 ? (size_t)msg->payloadlen : 0;
    if (mqtt->_handler != NULL) {
        _give_message(mqtt->_handler, msg->topic, (const char*)msg->payload, length,
                (uint8_t)msg->qos, msg->retain, msg->mid);
        return;
    }
    _pending_t* p = calloc(1, sizeof(*p));
    if (p == NULL) {
        return;
    }
    p->topic = strdup(msg->topic);
    p->payload = malloc(length > 0 ? length : 1);
    if (p->topic == NULL || p->payload == NULL) {
        _pending_free(p);
        return;
    }
    if (length > 0) {
        memcpy(p->payload, msg->payload, length);
    }
    p->payload_length = length;
    p->qos = (uint8_t)msg->qos;
    p->retain = msg->retain;
    p->mid = msg->mid;
    _pending_push(mqtt, p);
}

/* The connection is gone, as rc and the disconnect libmosquitto reported
 * say. */
static ebisu_mqtt_code_t _lost(ebisu_mosquitto_mqtt_t* mqtt, int rc,
        ebisu_mqtt_status_t* status)
{
    mqtt->_connected = false;
    if (mqtt->_disconnected && mqtt->_disconnect_rc != MOSQ_ERR_SUCCESS) {
        rc = mqtt->_disconnect_rc;
    }
    switch (rc) {
        case MOSQ_ERR_KEEPALIVE:
            return EBISU_MQTT_ERR_PING_TIMEOUT;
        case MOSQ_ERR_PROTOCOL:
            return EBISU_MQTT_ERR_PROTOCOL;
        case MOSQ_ERR_MALFORMED_PACKET:
        case MOSQ_ERR_MALFORMED_UTF8:
            return EBISU_MQTT_ERR_MALFORMED;
        case MOSQ_ERR_NOMEM:
            return EBISU_MQTT_ERR_ALLOCATION;
        case MOSQ_ERR_CONN_LOST:
            status->sock_error = EBISU_SOCK_ERROR_CLOSED;
            return EBISU_MQTT_ERR_CLOSED;
        case MOSQ_ERR_ERRNO:
            status->sock_error = EBISU_SOCK_ERROR_OTHER;
            status->sock_error_detail = errno;
            return EBISU_MQTT_ERR_RECV;
        case MOSQ_ERR_TLS:
            status->sock_error = EBISU_SOCK_ERROR_TLS;
            return EBISU_MQTT_ERR_RECV;
        default:
            return EBISU_MQTT_ERR_RECV;
    }
}

/* Runs libmosquitto's loop a turn of at most ms. */
static int _turn(ebisu_mosquitto_mqtt_t* mqtt, uint32_t ms)
{
    const int timeout = (int)(ms < TURN_MS ? ms : TURN_MS);
    int rc = mosquitto_loop(mqtt->_mosq, timeout, 1);
    if (rc == MOSQ_ERR_SUCCESS && mqtt->_disconnected) {
        rc = mqtt->_disconnect_rc != MOSQ_ERR_SUCCESS ? mqtt->_disconnect_rc : MOSQ_ERR_CONN_LOST;
    }
    return rc;
}

/* Ends the connection, saying DISCONNECT on one the broker accepted, and lets
 * libmosquitto close the socket. */
static void _close(ebisu_mosquitto_mqtt_t* mqtt)
{
    if (mqtt->_mosq == NULL) {
        return;
    }
    if (mosquitto_disconnect(mqtt->_mosq) == MOSQ_ERR_SUCCESS) {
        mosquitto_loop(mqtt->_mosq, 100, 1);
    }
    mqtt->_connected = false;
}

/* Waits until the deadline for the connection libmosquitto began to come
 * about, on its socket. */
static ebisu_mqtt_code_t _wait_connected(ebisu_mosquitto_mqtt_t* mqtt, uint64_t deadline,
        ebisu_mqtt_status_t* status)
{
    struct pollfd pfd;
    pfd.fd = mosquitto_socket(mqtt->_mosq);
    pfd.events = POLLOUT;
    for (;;) {
        pfd.revents = 0;
        const uint64_t now = _now_ms();
        const uint64_t left = now < deadline ? deadline - now : 0;
        const int ready = poll(&pfd, 1, left > INT_MAX ? INT_MAX : (int)left);
        if (ready > 0) {
            break;
        }
        if (ready == 0) {
            status->sock_error = EBISU_SOCK_ERROR_TIMEOUT;
            return EBISU_MQTT_ERR_CONNECT;
        }
        if (errno != EINTR) {
            status->sock_error = EBISU_SOCK_ERROR_OTHER;
            status->sock_error_detail = errno;
            return EBISU_MQTT_ERR_CONNECT;
        }
    }
    int error = 0;
    socklen_t length = sizeof(error);
    if (getsockopt(pfd.fd, SOL_SOCKET, SO_ERROR, &error, &length) != 0) {
        error = errno;
    }
    if (error != 0) {
        // As errno has it, as for a connection refused at once.
        status->sock_error = EBISU_SOCK_ERROR_CONNECT;
        status->sock_error_detail = error;
        return EBISU_MQTT_ERR_CONNECT;
    }
    return EBISU_MQTT_OK;
}

static bool _will_carried(const ebisu_mqtt_message_t* will)
{
    return will->topic != NULL && will->topic_length <= STRING_MAX &&
        strlen(will->topic) == will->topic_length &&
        ebisu_mqtt_is_topic_name(will->topic, will->topic_length) &&
        (will->payload != NULL || will->payload_length == 0) &&
        will->payload_length <= STRING_MAX && will->qos <= 1;
}

static ebisu_mqtt_code_t _connect(ebisu_mqtt_t* self, const ebisu_mqtt_connect_t* c,
        ebisu_mqtt_status_t* out_status)
{
    ebisu_mosquitto_mqtt_t* mqtt = EBISU_CONTAINER_OF(self, ebisu_mosquitto_mqtt_t, base);
    ebisu_mqtt_status_t local;
    ebisu_mqtt_status_t* status = out_status != NULL ? out_status : &local;
    _status_init(status);
    if (mqtt->_connected || c == NULL || c->host == NULL || c->client_id == NULL ||
            (c->version != EBISU_MQTT_VERSION_3_1 && c->version != EBISU_MQTT_VERSION_3_1_1) ||
            strlen(c->client_id) > STRING_MAX ||
            (c->username != NULL && strlen(c->username) > STRING_MAX) ||
            (c->password != NULL && strlen(c->password) > STRING_MAX) ||
            (c->will != NULL && !_will_carried(c->will)) ||
            // libmosquitto takes none shorter than 5 seconds.
            (c->keep_alive_sec > 0 && c->keep_alive_sec < 5) ||
            (c->tls && mqtt->_ca_file == NULL && mqtt->_ca_path == NULL)) {
        return EBISU_MQTT_ERR_FAIL;
    }
    // A client of the connection's own, as its identifier and clean session
    // are its, which clears what the last left.
    if (mqtt->_mosq == NULL) {
        mqtt->_mosq = mosquitto_new(c->client_id, c->clean_session, mqtt);
        if (mqtt->_mosq == NULL) {
            return errno == ENOMEM ? EBISU_MQTT_ERR_ALLOCATION : EBISU_MQTT_ERR_FAIL;
        }
    } else if (mosquitto_reinitialise(mqtt->_mosq, c->client_id, c->clean_session, mqtt) !=
            MOSQ_ERR_SUCCESS) {
        return EBISU_MQTT_ERR_FAIL;
    }
    _pending_clear(mqtt);
    memset(mqtt->_qos1, 0, sizeof(mqtt->_qos1));
    struct mosquitto* mosq = mqtt->_mosq;
    mosquitto_connect_with_flags_callback_set(mosq, _on_connect);
    mosquitto_disconnect_callback_set(mosq, _on_disconnect);
    mosquitto_subscribe_callback_set(mosq, _on_subscribe);
    mosquitto_publish_callback_set(mosq, _on_publish);
    mosquitto_message_callback_set(mosq, _on_message);
    mosquitto_int_option(mosq, MOSQ_OPT_PROTOCOL_VERSION,
            c->version == EBISU_MQTT_VERSION_3_1 ? MQTT_PROTOCOL_V31 : MQTT_PROTOCOL_V311);
    if (mosquitto_username_pw_set(mosq, c->username, c->password) != MOSQ_ERR_SUCCESS) {
        return EBISU_MQTT_ERR_FAIL;
    }
    if (c->will != NULL && mosquitto_will_set(mosq, c->will->topic, (int)c->will->payload_length,
                c->will->payload, c->will->qos, c->will->retain) != MOSQ_ERR_SUCCESS) {
        return EBISU_MQTT_ERR_FAIL;
    }
    if (c->tls && mosquitto_tls_set(mosq, mqtt->_ca_file, mqtt->_ca_path, NULL, NULL, NULL) !=
            MOSQ_ERR_SUCCESS) {
        return EBISU_MQTT_ERR_FAIL;
    }
    if (mqtt->_set_up != NULL && !mqtt->_set_up(mosq, mqtt->_set_up_data)) {
        return EBISU_MQTT_ERR_FAIL;
    }

    mqtt->_connacked = false;
    mqtt->_connack = -1;
    mqtt->_session_present = false;
    mqtt->_disconnected = false;
    mqtt->_disconnect_rc = MOSQ_ERR_SUCCESS;
    // The timeout counts from here, and bounds all but looking the host up,
    // which libmosquitto's connect does as long as the system does: the
    // connection it then begins, without waiting for it, is waited for here.
    const uint64_t deadline = _now_ms() + mqtt->_timeout_ms;
    int rc = mosquitto_connect_async(mosq, c->host, c->port, c->keep_alive_sec);
    if (rc != MOSQ_ERR_SUCCESS) {
        switch (rc) {
            case MOSQ_ERR_EAI:
                status->sock_error = EBISU_SOCK_ERROR_DNS;
                break;
            case MOSQ_ERR_ERRNO:
                status->sock_error = EBISU_SOCK_ERROR_CONNECT;
                status->sock_error_detail = errno;
                break;
            case MOSQ_ERR_TLS:
                status->sock_error = EBISU_SOCK_ERROR_TLS;
                break;
            case MOSQ_ERR_NOMEM:
                return EBISU_MQTT_ERR_ALLOCATION;
            default:
                break;
        }
        return EBISU_MQTT_ERR_CONNECT;
    }
    const ebisu_mqtt_code_t connected = _wait_connected(mqtt, deadline, status);
    if (connected != EBISU_MQTT_OK) {
        // Its socket closed with it, with nothing sent over it: the next
        // connect makes another.
        mosquitto_destroy(mosq);
        mqtt->_mosq = NULL;
        return connected;
    }
    mqtt->_connected = true;
    // CONNACK, whatever else comes behind it kept for what comes next.
    mqtt->_handler = NULL;
    while (!mqtt->_connacked) {
        const uint64_t now = _now_ms();
        if (now >= deadline) {
            _close(mqtt);
            status->sock_error = EBISU_SOCK_ERROR_TIMEOUT;
            return EBISU_MQTT_ERR_RECV;
        }
        rc = _turn(mqtt, (uint32_t)(deadline - now));
        // A CONNACK that refused is followed by the connection's end.
        if (rc != MOSQ_ERR_SUCCESS && !mqtt->_connacked) {
            return _lost(mqtt, rc, status);
        }
    }
    status->connack = mqtt->_connack;
    // MQTT 3.1 has none: that bit of its CONNACK is reserved.
    status->session_present = c->version == EBISU_MQTT_VERSION_3_1_1 && mqtt->_session_present;
    if (mqtt->_connack != 0) {
        _close(mqtt);
        return EBISU_MQTT_ERR_REFUSED;
    }
    return EBISU_MQTT_OK;
}

/* Sends one SUBSCRIBE of count filters at qos, and waits for its SUBACK, its
 * codes into granted. */
static ebisu_mqtt_code_t _subscribe_one(ebisu_mosquitto_mqtt_t* mqtt, char* const* filters,
        int count, int qos, uint8_t* granted, ebisu_mqtt_status_t* status)
{
    mqtt->_granted = granted;
    mqtt->_granted_count = count;
    mqtt->_subacked = false;
    mqtt->_sub_mid = 0;
    int rc = mosquitto_subscribe_multiple(mqtt->_mosq, &mqtt->_sub_mid, count, filters, qos, 0,
            NULL);
    if (rc == MOSQ_ERR_NOMEM) {
        return EBISU_MQTT_ERR_ALLOCATION;
    }
    if (rc == MOSQ_ERR_INVAL || rc == MOSQ_ERR_MALFORMED_UTF8) {
        // Refused, and nothing sent.
        return EBISU_MQTT_ERR_FAIL;
    }
    if (rc != MOSQ_ERR_SUCCESS) {
        _close(mqtt);
        return _lost(mqtt, rc, status);
    }
    const uint64_t deadline = _now_ms() + mqtt->_timeout_ms;
    while (!mqtt->_subacked) {
        const uint64_t now = _now_ms();
        if (now >= deadline) {
            _close(mqtt);
            status->sock_error = EBISU_SOCK_ERROR_TIMEOUT;
            return EBISU_MQTT_ERR_RECV;
        }
        rc = _turn(mqtt, (uint32_t)(deadline - now));
        if (rc != MOSQ_ERR_SUCCESS) {
            return _lost(mqtt, rc, status);
        }
    }
    // A code for each, each the QoS asked for or lower, or 0x80, as MQTT
    // 3.1.1 has the broker answer.
    bool expected = mqtt->_sub_qos_count == count;
    for (int i = 0; i < count && expected; ++i) {
        expected = granted[i] <= qos || granted[i] == 0x80;
    }
    if (!expected) {
        _close(mqtt);
        status->detail = 0x90;
        return EBISU_MQTT_ERR_PROTOCOL;
    }
    return EBISU_MQTT_OK;
}

static ebisu_mqtt_code_t _subscribe(ebisu_mqtt_t* self,
        const ebisu_mqtt_subscription_t* subscriptions, size_t count,
        const ebisu_mqtt_handler_t* handler, uint8_t* out_granted,
        ebisu_mqtt_status_t* out_status)
{
    ebisu_mosquitto_mqtt_t* mqtt = EBISU_CONTAINER_OF(self, ebisu_mosquitto_mqtt_t, base);
    ebisu_mqtt_status_t local;
    ebisu_mqtt_status_t* status = out_status != NULL ? out_status : &local;
    _status_init(status);
    if (!mqtt->_connected || subscriptions == NULL || count == 0 || count > INT_MAX ||
            out_granted == NULL || handler == NULL || handler->on_message == NULL ||
            handler->on_puback == NULL) {
        return EBISU_MQTT_ERR_FAIL;
    }
    bool same_qos = true;
    for (size_t k = 0; k < count; ++k) {
        // libmosquitto refuses a filter MQTT doesn't allow: all of them
        // first, so that none is subscribed to rather than some.
        if (subscriptions[k].topic == NULL || subscriptions[k].qos > 1 ||
                strlen(subscriptions[k].topic) > STRING_MAX ||
                mosquitto_sub_topic_check(subscriptions[k].topic) != MOSQ_ERR_SUCCESS) {
            return EBISU_MQTT_ERR_FAIL;
        }
        same_qos = same_qos && subscriptions[k].qos == subscriptions[0].qos;
    }
    char** filters = malloc(count * sizeof(char*));
    if (filters == NULL) {
        return EBISU_MQTT_ERR_ALLOCATION;
    }
    for (size_t k = 0; k < count; ++k) {
        // libmosquitto takes them as char*, and copies them.
        filters[k] = (char*)subscriptions[k].topic;
    }
    mqtt->_handler = handler;
    _deliver_pending(mqtt, handler);
    ebisu_mqtt_code_t res = EBISU_MQTT_OK;
    if (same_qos) {
        // In one SUBSCRIBE, as libmosquitto sends it at one QoS.
        res = _subscribe_one(mqtt, filters, (int)count, subscriptions[0].qos, out_granted,
                status);
    } else {
        for (size_t k = 0; k < count && res == EBISU_MQTT_OK; ++k) {
            res = _subscribe_one(mqtt, &filters[k], 1, subscriptions[k].qos, &out_granted[k],
                    status);
        }
    }
    mqtt->_handler = NULL;
    mqtt->_granted = NULL;
    free(filters);
    return res;
}

static ebisu_mqtt_code_t _publish(ebisu_mqtt_t* self, const ebisu_mqtt_message_t* message,
        uint16_t* out_packet_id, ebisu_mqtt_status_t* out_status)
{
    ebisu_mosquitto_mqtt_t* mqtt = EBISU_CONTAINER_OF(self, ebisu_mosquitto_mqtt_t, base);
    ebisu_mqtt_status_t local;
    ebisu_mqtt_status_t* status = out_status != NULL ? out_status : &local;
    _status_init(status);
    if (out_packet_id != NULL) {
        *out_packet_id = 0;
    }
    if (!mqtt->_connected || message == NULL || message->qos > 1 || message->topic == NULL ||
            message->topic_length > STRING_MAX ||
            strlen(message->topic) != message->topic_length ||
            (message->payload == NULL && message->payload_length > 0) ||
            !ebisu_mqtt_is_topic_name(message->topic, message->topic_length)) {
        return EBISU_MQTT_ERR_FAIL;
    }
    const size_t id_size = message->qos == 1 ? 2 : 0;
    if (message->payload_length > REMAINING_LENGTH_MAX - 2 - message->topic_length - id_size ||
            message->payload_length > INT_MAX) {
        return EBISU_MQTT_ERR_TOO_LARGE_DATA;
    }
    // libmosquitto gives each message an identifier of its own, sent again
    // or not: the one it had, and DUP, aren't libmosquitto's to send.
    int mid = 0;
    const int rc = mosquitto_publish(mqtt->_mosq, &mid, message->topic,
            (int)message->payload_length, message->payload, message->qos, message->retain);
    if (message->qos == 1 && mid > 0) {
        if (out_packet_id != NULL) {
            *out_packet_id = (uint16_t)mid;
        }
    }
    switch (rc) {
        case MOSQ_ERR_SUCCESS:
            if (message->qos == 1) {
                _qos1_mark(mqtt, mid, true);
            }
            return EBISU_MQTT_OK;
        case MOSQ_ERR_PAYLOAD_SIZE:
        case MOSQ_ERR_OVERSIZE_PACKET:
            return EBISU_MQTT_ERR_TOO_LARGE_DATA;
        case MOSQ_ERR_NOMEM:
            return EBISU_MQTT_ERR_ALLOCATION;
        case MOSQ_ERR_INVAL:
            return EBISU_MQTT_ERR_FAIL;
        default:
            _close(mqtt);
            if (rc == MOSQ_ERR_ERRNO) {
                status->sock_error = EBISU_SOCK_ERROR_OTHER;
                status->sock_error_detail = errno;
            }
            return EBISU_MQTT_ERR_SEND;
    }
}

static ebisu_mqtt_code_t _wait(ebisu_mqtt_t* self, uint32_t timeout_ms,
        const ebisu_mqtt_handler_t* handler, ebisu_mqtt_status_t* out_status)
{
    ebisu_mosquitto_mqtt_t* mqtt = EBISU_CONTAINER_OF(self, ebisu_mosquitto_mqtt_t, base);
    ebisu_mqtt_status_t local;
    ebisu_mqtt_status_t* status = out_status != NULL ? out_status : &local;
    _status_init(status);
    if (!mqtt->_connected || handler == NULL || handler->on_message == NULL ||
            handler->on_puback == NULL) {
        return EBISU_MQTT_ERR_FAIL;
    }
    const uint64_t start = _now_ms();
    mqtt->_handler = handler;
    _deliver_pending(mqtt, handler);
    ebisu_mqtt_code_t res = EBISU_MQTT_OK;
    // A turn at most: libmosquitto sends PINGREQ as the keep-alive asks
    // within it.
    const int rc = _turn(mqtt, timeout_ms);
    if (rc != MOSQ_ERR_SUCCESS) {
        res = _lost(mqtt, rc, status);
    }
    mqtt->_handler = NULL;
    const uint64_t waited = _now_ms() - start;
    status->waited_ms = waited > UINT32_MAX ? UINT32_MAX : (uint32_t)waited;
    return res;
}

static void _disconnect(ebisu_mqtt_t* self)
{
    ebisu_mosquitto_mqtt_t* mqtt = EBISU_CONTAINER_OF(self, ebisu_mosquitto_mqtt_t, base);
    if (mqtt->_connected) {
        _close(mqtt);
    }
    _pending_clear(mqtt);
}

static const ebisu_mqtt_ops_t _ops = {
    _connect, _subscribe, _publish, _wait, _disconnect
};

void ebisu_mosquitto_mqtt_init(ebisu_mosquitto_mqtt_t* mqtt)
{
    memset(mqtt, 0, sizeof(*mqtt));
    mqtt->base.ops = &_ops;
    mqtt->_timeout_ms = DEFAULT_TIMEOUT_MS;
}

void ebisu_mosquitto_mqtt_destroy(ebisu_mosquitto_mqtt_t* mqtt)
{
    if (mqtt->_connected) {
        _close(mqtt);
    }
    _pending_clear(mqtt);
    if (mqtt->_mosq != NULL) {
        mosquitto_destroy(mqtt->_mosq);
        mqtt->_mosq = NULL;
    }
}

void ebisu_mosquitto_mqtt_set_ca(ebisu_mosquitto_mqtt_t* mqtt, const char* ca_file,
        const char* ca_path)
{
    mqtt->_ca_file = ca_file;
    mqtt->_ca_path = ca_path;
}

void ebisu_mosquitto_mqtt_set_cb_set_up(ebisu_mosquitto_mqtt_t* mqtt,
        EBISU_MOSQUITTO_CB_SET_UP cb, void* userdata)
{
    mqtt->_set_up = cb;
    mqtt->_set_up_data = userdata;
}

void ebisu_mosquitto_mqtt_set_timeout(ebisu_mosquitto_mqtt_t* mqtt, uint32_t timeout_ms)
{
    if (timeout_ms > 0) {
        mqtt->_timeout_ms = timeout_ms;
    }
}
/* vim:set ts=4 sts=4 sw=4 et fenc=UTF-8 ff=unix: */
