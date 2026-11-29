#include <string.h>
#include <stdint.h>
#include <time.h>

#include "kii_mqtt_task.h"
#include <ebisu_mem.h>
#include <ebisu_retry.h>
#include "kii.h"
#include "kii_impl.h"
#include "kii_session_impl.h"
#include <ebisu_mqtt.h>

static void _delay_ms(kii_t* kii, uint32_t msec)
{
    kii->_system->ops->delay_ms(kii->_system, msec);
}

#ifdef EBISU_NO_LOG
#define _log_event(kii, event, detail) ((void)0)
#else
static const char* const event_names[] = {
    "KII_MQTT_EVENT_INSTALL_FAILED",
    "KII_MQTT_EVENT_ENDPOINT_FAILED",
    "KII_MQTT_EVENT_CONNECT_FAILED",
    "KII_MQTT_EVENT_CONNACK",
    "KII_MQTT_EVENT_SUBACK",
    "KII_MQTT_EVENT_SEND_FAILED",
    "KII_MQTT_EVENT_RECV_FAILED",
    "KII_MQTT_EVENT_CLOSED_BY_BROKER",
    "KII_MQTT_EVENT_UNEXPECTED_PACKET",
    "KII_MQTT_EVENT_PING_TIMEOUT",
    "KII_MQTT_EVENT_MESSAGE_TOO_LARGE",
    "KII_MQTT_EVENT_MESSAGE_MALFORMED"
};
/* A name for each event, which fails to compile once an event is added
   without one. */
typedef char event_names_has_each[
    sizeof(event_names) / sizeof(event_names[0]) == KII_MQTT_EVENT_MESSAGE_MALFORMED + 1 ? 1 : -1];

// Logs an event with the logger set by kii_set_logger(), if any: a CONNACK
// or a SUBACK that accepts as information, and every other event as a
// warning, as each makes the task reconnect, wait or drop a message.
static void _log_event(kii_t* kii, kii_mqtt_event_t event, uint32_t detail)
{
    bool accepted = (event == KII_MQTT_EVENT_CONNACK && detail == 0) ||
        (event == KII_MQTT_EVENT_SUBACK && detail != 0x80);
    if (kii->_logger == NULL) {
        return;
    }
    if ((unsigned)event >= sizeof(event_names) / sizeof(event_names[0])) {
        _kii_log(kii, EBISU_LOG_WARNING, "MQTT task: event %d, detail %lu", (int)event,
                (unsigned long)detail);
        return;
    }
    _kii_log(kii, accepted ? EBISU_LOG_INFO : EBISU_LOG_WARNING, "MQTT task: %s, detail %lu",
            event_names[event], (unsigned long)detail);
}
#endif

// Tells the logger and the event callback, if there are any.
static void _event(kii_t* kii, kii_mqtt_event_t event, uint32_t detail)
{
    _log_event(kii, event, detail);
    if (kii->_cb_mqtt_event != NULL) {
        kii->_cb_mqtt_event(event, detail, kii->_mqtt_event_data);
    }
}

#define WAIT_MS 1000
/* The wait before another attempt to reach the cloud doubles from the first of
 * these to the second, unless kii_set_mqtt_retry_wait_max() set another, and
 * what the task waits is half to all of that. */
#define RETRY_WAIT_MIN_MS 2000
#define RETRY_WAIT_MAX_MS 300000
/* A connection lost within this long of being subscribed is a failure like any
 * other, and the waits go on doubling, so that a broker that closes
 * connections as soon as they are made, as it does when another client
 * connects with the same client ID, isn't reconnected to every few seconds.
 * One that stayed subscribed longer starts the waits again. */
#define RETRY_RESET_MS 30000
/* A broker that cannot be reached after this many attempts may have moved, so
 * the task asks for the endpoint again. */
#define MAX_CONNECT_FAILURES 8
/* How often kii_mqtt_publish() looks at what the task has done with its
 * message. */
#define PUBLISH_POLL_MS 10
/* The longest remaining length four bytes can carry. */
#define MQTT_REMAINING_LENGTH_MAX ((size_t)268435455UL)
/* A turn of 0 would have the task wait for a packet without ever waiting. */
#if KII_MQTT_RECV_WAIT_TURN_MS < 1
#error "KII_MQTT_RECV_WAIT_TURN_MS must be 1 or more"
#endif

// What kii_mqtt_publish() and the task share is guarded by the lock set by
// kii_set_mqtt_lock(). Without one, no call can give the task a message, so the
// task finds none.
static void _pub_lock(kii_t* kii)
{
    kii->_mqtt_lock->ops->lock(kii->_mqtt_lock);
}

static void _pub_unlock(kii_t* kii)
{
    kii->_mqtt_lock->ops->unlock(kii->_mqtt_lock);
}

void _kii_mqtt_publish_open(kii_t* kii, bool open)
{
    if (kii->_mqtt_lock == NULL) {
        kii->_mqtt_pub_open = open;
        return;
    }
    _pub_lock(kii);
    kii->_mqtt_pub_open = open;
    _pub_unlock(kii);
}

// Takes a message waiting to be sent, if there is one, so that its caller waits
// for the send to end.
static bool _publish_take(kii_t* kii)
{
    if (kii->_mqtt_lock == NULL) {
        return false;
    }
    _pub_lock(kii);
    const bool taken = kii->_mqtt_pub_state == KII_MQTT_PUB_QUEUED;
    if (taken) {
        kii->_mqtt_pub_state = KII_MQTT_PUB_SENDING;
    }
    _pub_unlock(kii);
    return taken;
}

// A PUBACK of a message sent at QoS 1 on this connection, as the MQTT client
// checked it is: of the one awaited, which is then done, or of one before it
// whose caller stopped waiting, late and no surprise.
static void _publish_acked(kii_t* kii, uint16_t id)
{
    if (kii->_mqtt_lock == NULL) {
        return;
    }
    _pub_lock(kii);
    const bool awaited = kii->_mqtt_pub_state == KII_MQTT_PUB_AWAITING_PUBACK &&
        kii->_mqtt_pub.packet_id == id;
    if (awaited) {
        kii->_mqtt_pub_result = KII_ERR_OK;
        kii->_mqtt_pub_state = KII_MQTT_PUB_DONE;
    }
    _pub_unlock(kii);
    if (!awaited) {
        _kii_log(kii, EBISU_LOG_INFO,
                "MQTT task: the PUBACK of message %u came after kii_mqtt_publish() "
                "had stopped waiting for it.", (unsigned)id);
    }
}

// On a connection the broker accepted, a message at QoS 1 that the last one
// left unacknowledged is sent again, with DUP and its packet identifier, as
// MQTT has a client do on a session the broker kept: on a clean session too,
// as its caller waits for it to be acknowledged. One whose caller stopped
// waiting isn't, and no PUBACK of it comes on this connection.
static void _publish_reconnected(kii_t* kii)
{
    if (kii->_mqtt_lock == NULL) {
        return;
    }
    _pub_lock(kii);
    if (kii->_mqtt_pub_state == KII_MQTT_PUB_AWAITING_PUBACK) {
        kii->_mqtt_pub.dup = true;
        kii->_mqtt_pub_state = KII_MQTT_PUB_QUEUED;
    }
    _pub_unlock(kii);
}

// As the task ends: a message not yet done fails, and no call can give
// another until the task is started again. One taken and not yet sent, as the
// task was stopped between the two, fails too: its caller waits for it however
// long, as for a send under way.
static void _publish_close(kii_t* kii)
{
    if (kii->_mqtt_lock == NULL) {
        kii->_mqtt_pub_open = false;
        return;
    }
    _pub_lock(kii);
    kii->_mqtt_pub_open = false;
    const uint8_t pub_state = kii->_mqtt_pub_state;
    if (pub_state == KII_MQTT_PUB_QUEUED || pub_state == KII_MQTT_PUB_SENDING ||
            pub_state == KII_MQTT_PUB_AWAITING_PUBACK) {
        kii->_mqtt_pub_result = KII_ERR_FAIL;
        kii->_mqtt_pub_state = KII_MQTT_PUB_DONE;
    }
    _pub_unlock(kii);
}

void _init_mqtt_state(kii_t* kii, mqtt_state_t* state)
{
    state->kii = kii;
    memset(&state->endpoint, 0x00, sizeof(kii_mqtt_endpoint_t));
    memset(&state->ins_id, 0x00, sizeof(state->ins_id));
    state->info.error = KII_MQTT_ERR_OK;
    state->info.task_state = KII_MQTT_ST_INSTALL_PUSH;
    if (kii->_mqtt_endpoint_given) {
        // The application's own: connect with it, nothing to install.
        state->endpoint = kii->_mqtt_endpoint;
        state->info.task_state = KII_MQTT_ST_SOCK_CONNECT;
    } else if (kii->_onboarded_thing_id[0] != '\0' &&
            strcmp(kii->_onboarded_thing_id, kii->_author.author_id) == 0) {
        // Onboarding installed push and returned the endpoint: connect with it.
        state->ins_id = kii->_onboarded_installation_id;
        state->endpoint = kii->_mqtt_endpoint;
        state->info.task_state = KII_MQTT_ST_SOCK_CONNECT;
    } else if (_kii_session_onboards_for_endpoint(kii)) {
        // Onboarding again installs push and returns the endpoint: an
        // installation made first would be replaced, and left behind.
        state->info.task_state = KII_MQTT_ST_GET_ENDPOINT;
    }
    state->connected = false;
    state->retry_wait_ms = RETRY_WAIT_MIN_MS;
    state->wait_left_ms = 0;
    state->connect_failures = 0;
    state->subscribed = false;
    state->subscribed_time_ms = 0;
    state->subscribed_since_ms = 0;
    state->dropped = false;
}

/* Waits longer each time, so that devices do not keep at a cloud that is
 * refusing them or down, and part of the way at random, so that the ones that
 * lost it together do not come back together: ebisu_retry.h's waits, with the
 * device's seed. The task keeps the wait and doubles it, where
 * ebisu_retry_wait() counts the failures; the waits are the same. They are
 * even, so each is spread over half to all of it. */

/* What tells this device from the others, for the seed: the thing's ID. With
 * an endpoint of the application's there may be no thing: then the client
 * identifier set, or else the endpoint's username and topic together, since
 * devices may share a broker's account and differ in topic, which is the
 * client identifier by default, or the other way round. Without any, every
 * device would wait alike. */
static uint32_t _retry_seed(const mqtt_state_t* state)
{
    const kii_t* kii = state->kii;
    if (kii->_author.author_id[0] != '\0') {
        return ebisu_retry_seed(kii->_author.author_id);
    }
    if (kii->_mqtt_client_id != NULL && kii->_mqtt_client_id[0] != '\0') {
        return ebisu_retry_seed(kii->_mqtt_client_id);
    }
    if (_kii_mqtt_endpoint_terminated(&state->endpoint)) {
        /* The topic's turned, so that the same text in both doesn't cancel. */
        uint32_t topic = ebisu_retry_seed(state->endpoint.topic);
        return ebisu_retry_seed(state->endpoint.username) ^ ((topic << 16) | (topic >> 16));
    }
    return ebisu_retry_seed("");
}

static void _schedule_retry(mqtt_state_t* state)
{
    const uint32_t max_ms = state->kii->_mqtt_retry_wait_max_ms != 0 ?
        state->kii->_mqtt_retry_wait_max_ms : RETRY_WAIT_MAX_MS;
    // A longest wait shorter than the first wait cuts that short too.
    uint32_t wait_ms = state->retry_wait_ms < max_ms ? state->retry_wait_ms : max_ms;
    uint32_t seed = _retry_seed(state);

    state->wait_left_ms = ebisu_retry_spread(wait_ms, seed);
    state->retry_wait_ms = (wait_ms > max_ms / 2) ? max_ms : wait_ms * 2;
}

/* Whether a request that failed may succeed if tried again: the server said so,
 * or it never answered, which is no reason to stop on a device that can lose
 * its network at any time. */
static bool _is_temporary_error(kii_t* kii, kii_code_t res)
{
    switch (res) {
        case KII_ERR_SOCK_CONNECT:
        case KII_ERR_SOCK_CLOSE:
        case KII_ERR_SOCK_SEND:
        case KII_ERR_SOCK_RECV:
        case KII_ERR_TIMEOUT:
            return true;
        default:
            break;
    }
    uint16_t status_code = kii->_resp.status;
    return ((500 <= status_code && status_code < 600) || status_code == 429);
}

void _mqtt_state_install_push(mqtt_state_t* state)
{
    kii_t* kii = state->kii;
    kii_mqtt_task_info_t* task_info = &state->info;
    // The task's own request, with kii's HTTP socket, buffer and response,
    // which another task may use under the lock set by kii_set_http_lock():
    // held until the response is read, and not for a wait.
    ebisu_lock_acquire(kii->_http_lock);
    kii_code_t res = kii_install_push(kii, false, &state->ins_id);
    if (res != KII_ERR_OK) {
        _event(kii, KII_MQTT_EVENT_INSTALL_FAILED, kii->_resp.status);
        if (_is_temporary_error(kii, res)) {
            // Temporal error. Try again.
            _schedule_retry(state);
        } else {
            // Permanent error. Exit loop.
            task_info->error = KII_MQTT_ERR_INSTALLATION;
            task_info->task_state = KII_MQTT_ST_ERR_EXIT;
        }
    } else {
        task_info->task_state = KII_MQTT_ST_GET_ENDPOINT;
    }
    ebisu_lock_release(kii->_http_lock);
}

/* Gets new MQTT credentials the way the thing's token is renewed: by onboarding
 * again through Thing-IF, which renews the token too. */
static kii_code_t _onboard_for_endpoint(mqtt_state_t* state)
{
    kii_t* kii = state->kii;
    kii_code_t res = _kii_session_onboard_again(kii);
    if (res != KII_ERR_OK) {
        return res;
    }
    if (kii->_onboarded_thing_id[0] == '\0' ||
            strcmp(kii->_onboarded_thing_id, kii->_author.author_id) != 0) {
        /* Onboarding returned no endpoint: MQTT is not enabled. */
        return KII_ERR_FAIL;
    }
    state->ins_id = kii->_onboarded_installation_id;
    state->endpoint = kii->_mqtt_endpoint;
    return KII_ERR_OK;
}

void _mqtt_state_get_endpoint(mqtt_state_t* state)
{
    kii_t* kii = state->kii;
    kii_mqtt_task_info_t* task_info = &state->info;
    const bool onboards = _kii_session_onboards_for_endpoint(kii);
    if (!onboards && state->ins_id.id[0] == '\0') {
        // Without the password since the task skipped installing push for
        // onboarding to do it: Kii Cloud's API gives the endpoint of an
        // installation, which has to be made first.
        task_info->task_state = KII_MQTT_ST_INSTALL_PUSH;
        return;
    }
    _delay_ms(kii, WAIT_MS);
    // As in _mqtt_state_install_push(), after the wait.
    ebisu_lock_acquire(kii->_http_lock);
    kii_code_t res = onboards ?
        _onboard_for_endpoint(state) :
        kii_get_mqtt_endpoint(kii, state->ins_id.id, &state->endpoint);
    if (res != KII_ERR_OK) {
        _event(kii, KII_MQTT_EVENT_ENDPOINT_FAILED, kii->_resp.status);
        if (_is_temporary_error(kii, res)) {
            // Temporal error. Try again.
            _schedule_retry(state);
        } else {
            task_info->error = KII_MQTT_ERR_GET_ENDPOINT;
            task_info->task_state = KII_MQTT_ST_ERR_EXIT;
        }
    } else {
        task_info->task_state = KII_MQTT_ST_SOCK_CONNECT;
    }
    ebisu_lock_release(kii->_http_lock);
}

// Whether the system has a monotonic clock, which then times how long the
// connection has been subscribed, and kii_mqtt_publish()'s wait.
static bool _has_clock(const kii_t* kii)
{
    return (kii->_system != NULL && kii->_system->ops->monotonic_ms != NULL);
}

// The MQTT client the task drives, set by kii_set_mqtt().
static ebisu_mqtt_t* _client(kii_t* kii)
{
    return kii->_mqtt;
}

// a + b, or UINT32_MAX if that is more.
static uint32_t _add_ms(uint32_t a, uint32_t b)
{
    return b > UINT32_MAX - a ? UINT32_MAX : a + b;
}

// How long the connection has been subscribed, in milliseconds, at most
// UINT32_MAX.
static uint32_t _subscribed_ms(const mqtt_state_t* state)
{
    kii_t* kii = state->kii;
    if (!_has_clock(kii)) {
        return state->subscribed_time_ms;
    }
    uint64_t ms = kii->_system->ops->monotonic_ms(kii->_system) - state->subscribed_since_ms;
    return ms > UINT32_MAX ? UINT32_MAX : (uint32_t)ms;
}

// What the client hands the task: a message goes to the application's
// callback, a PUBACK to kii_mqtt_publish()'s message, and a message dropped,
// too large, to the events.
static void _on_message(const ebisu_mqtt_message_t* message, void* userdata)
{
    mqtt_state_t* state = (mqtt_state_t*)userdata;
    kii_t* kii = state->kii;
    kii_mqtt_message_t m;
    m.topic = message->topic;
    m.topic_length = message->topic_length;
    m.payload = message->payload;
    m.payload_length = message->payload_length;
    m.qos = message->qos == 1 ? KII_MQTT_QOS_1 : KII_MQTT_QOS_0;
    m.retain = message->retain;
    m.dup = message->dup;
    m.packet_id = message->packet_id;
    kii->_cb_mqtt_message(&m, kii->_mqtt_message_data);
}

static void _on_puback(uint16_t packet_id, void* userdata)
{
    mqtt_state_t* state = (mqtt_state_t*)userdata;
    _publish_acked(state->kii, packet_id);
}

static void _on_dropped(size_t length, void* userdata)
{
    mqtt_state_t* state = (mqtt_state_t*)userdata;
    _event(state->kii, KII_MQTT_EVENT_MESSAGE_TOO_LARGE, (uint32_t)length);
    state->dropped = true;
}

static void _handler(mqtt_state_t* state, ebisu_mqtt_handler_t* handler)
{
    handler->on_message = _on_message;
    handler->on_puback = _on_puback;
    handler->on_dropped = _on_dropped;
    handler->userdata = state;
}

// The event of a connection that failed, with why, as the client said, for
// kii_get_mqtt_sock_error() from the callback.
static void _failed(kii_t* kii, kii_mqtt_event_t event, uint32_t detail,
        const ebisu_mqtt_status_t* status)
{
    kii->_mqtt_sock_error = status->sock_error;
    kii->_mqtt_sock_error_detail = status->sock_error_detail;
    _event(kii, event, detail);
}

// After the client lost the connection, or ended it, with code: the event that
// says why, a wait, and a new connection. The task's state at the time is the
// detail of a send or a receive that failed.
static void _lost(mqtt_state_t* state, ebisu_mqtt_code_t code, const ebisu_mqtt_status_t* status)
{
    kii_t* kii = state->kii;
    switch (code) {
        case EBISU_MQTT_ERR_SEND:
            _failed(kii, KII_MQTT_EVENT_SEND_FAILED, state->info.task_state, status);
            break;
        case EBISU_MQTT_ERR_RECV:
            _failed(kii, KII_MQTT_EVENT_RECV_FAILED, state->info.task_state, status);
            break;
        case EBISU_MQTT_ERR_CLOSED:
            _event(kii, KII_MQTT_EVENT_CLOSED_BY_BROKER, 0);
            break;
        case EBISU_MQTT_ERR_PING_TIMEOUT:
            _event(kii, KII_MQTT_EVENT_PING_TIMEOUT, kii->_keep_alive_interval);
            break;
        case EBISU_MQTT_ERR_PROTOCOL:
            _event(kii, KII_MQTT_EVENT_UNEXPECTED_PACKET, status->detail);
            break;
        case EBISU_MQTT_ERR_MALFORMED:
            _event(kii, KII_MQTT_EVENT_MESSAGE_MALFORMED, status->detail);
            break;
        default:
            break;
    }
    _delay_ms(kii, WAIT_MS);
    state->info.task_state = KII_MQTT_ST_RECONNECT;
}

// The client's buffer has no room for what the task is to send: CONNECT, with
// its credentials, or SUBSCRIBE.
static void _insufficient_buff(mqtt_state_t* state)
{
    state->info.error = KII_MQTT_ERR_INSUFFICIENT_BUFF;
    state->info.task_state = KII_MQTT_ST_ERR_EXIT;
}

void _mqtt_state_sock_connect(mqtt_state_t* state)
{
    kii_t* kii = state->kii;
    kii_mqtt_task_info_t* task_info = &state->info;
    kii_mqtt_endpoint_t* endpoint = &state->endpoint;

    ebisu_mqtt_message_t will;
    const kii_mqtt_will_t* kii_will = kii->_mqtt_will;
    if (kii_will != NULL) {
        will.topic = kii_will->topic;
        will.topic_length = strlen(kii_will->topic);
        will.payload = kii_will->message;
        will.payload_length = kii_will->message_length;
        will.qos = kii_will->qos == KII_MQTT_QOS_1 ? 1 : 0;
        will.retain = kii_will->retain;
        will.dup = false;
        will.packet_id = 0;
    }
    ebisu_mqtt_connect_t c;
    c.host = endpoint->host;
    c.port = kii->_insecure_mqtt ? endpoint->port_tcp : endpoint->port_ssl;
    c.tls = !kii->_insecure_mqtt;
    c.version = kii->_mqtt_version == KII_MQTT_VERSION_3_1 ?
        EBISU_MQTT_VERSION_3_1 : EBISU_MQTT_VERSION_3_1_1;
    // The topic, unless one is set.
    c.client_id = kii->_mqtt_client_id != NULL ? kii->_mqtt_client_id : endpoint->topic;
    c.username = endpoint->username;
    c.password = endpoint->password;
    // kii_start_push_task() keeps it to 16 bits.
    c.keep_alive_sec = kii->_keep_alive_interval;
    c.clean_session = kii->_mqtt_clean_session;
    c.will = kii_will != NULL ? &will : NULL;

    ebisu_mqtt_status_t status;
    ebisu_mqtt_code_t res = _client(kii)->ops->connect(_client(kii), &c, &status);
    if (res == EBISU_MQTT_ERR_TOO_LARGE_DATA) {
        _insufficient_buff(state);
        return;
    }
    if (res == EBISU_MQTT_ERR_FAIL) {
        // The client refuses what it is given, and would whatever the task
        // waited: kmqtt without its socket, or with a receive timeout that
        // leaves the keep-alive no room.
        task_info->error = KII_MQTT_ERR_CLIENT;
        task_info->task_state = KII_MQTT_ST_ERR_EXIT;
        return;
    }
    if (res == EBISU_MQTT_ERR_CONNECT) {
        _failed(kii, KII_MQTT_EVENT_CONNECT_FAILED, state->connect_failures + 1, &status);
        _schedule_retry(state);
        if (++state->connect_failures >= MAX_CONNECT_FAILURES) {
            state->connect_failures = 0;
            // An endpoint of the application's can't be asked for again: go
            // on trying it.
            if (!kii->_mqtt_endpoint_given) {
                task_info->task_state = KII_MQTT_ST_GET_ENDPOINT;
            }
        }
        return;
    }
    state->connect_failures = 0;
    state->connected = true;
    if (status.connack < 0) {
        // Lost before CONNACK, or what came wasn't one.
        _lost(state, res, &status);
        return;
    }
    _event(kii, KII_MQTT_EVENT_CONNACK, (uint32_t)status.connack);
    if (status.connack == 4 || status.connack == 5) {
        // Bad user name or password, or not authorized: the broker refused the
        // credentials, as when they expired or were revoked. Presenting the
        // same ones again would be refused for ever: get new ones.
        // GET_ENDPOINT fetches them for the same installation, and if it is
        // no longer valid either, fails for good; or, for a session that
        // renews by onboarding again, onboards again. The client has closed
        // the connection.
        state->connected = false;
        if (kii->_mqtt_endpoint_given) {
            // Kii Cloud has none for an endpoint of the application's: ask the
            // application, and end the task if it has none either.
            if (kii->_cb_mqtt_credentials != NULL &&
                    kii->_cb_mqtt_credentials(&state->endpoint, kii->_mqtt_credentials_data) &&
                    _kii_mqtt_endpoint_terminated(&state->endpoint)) {
                _schedule_retry(state);
                task_info->task_state = KII_MQTT_ST_SOCK_CONNECT;
            } else {
                task_info->error = KII_MQTT_ERR_CREDENTIALS;
                task_info->task_state = KII_MQTT_ST_ERR_EXIT;
            }
            return;
        }
        _schedule_retry(state);
        task_info->task_state = KII_MQTT_ST_GET_ENDPOINT;
        return;
    }
    if (res != EBISU_MQTT_OK) {
        // Refused for another reason.
        _delay_ms(kii, WAIT_MS);
        task_info->task_state = KII_MQTT_ST_RECONNECT;
        return;
    }
    // A message at QoS 1 the last connection left unacknowledged is sent
    // again on this one.
    _publish_reconnected(kii);
    task_info->task_state = KII_MQTT_ST_RECV_SUBACK;
}

void _mqtt_state_recv_suback(mqtt_state_t* state)
{
    kii_t* kii = state->kii;
    kii_mqtt_task_info_t* task_info = &state->info;
    ebisu_mqtt_subscription_t subscription;
    subscription.topic = state->endpoint.topic;
    subscription.qos = kii->_mqtt_qos == KII_MQTT_QOS_1 ? 1 : 0;
    ebisu_mqtt_handler_t handler;
    _handler(state, &handler);
    uint8_t granted = 0x80;
    ebisu_mqtt_status_t status;
    state->dropped = false;
    ebisu_mqtt_code_t res = _client(kii)->ops->subscribe(_client(kii), &subscription, 1,
            &handler, &granted, &status);
    if (res == EBISU_MQTT_ERR_TOO_LARGE_DATA) {
        _insufficient_buff(state);
        return;
    }
    if (res != EBISU_MQTT_OK) {
        _lost(state, res, &status);
        return;
    }
    _event(kii, KII_MQTT_EVENT_SUBACK, granted);
    if (granted == 0x80) {
        _delay_ms(kii, WAIT_MS);
        task_info->task_state = KII_MQTT_ST_RECONNECT;
        return;
    }
    // Connected and subscribed. Lost within RETRY_RESET_MS, it is one more
    // failure; lost after, a new one.
    state->subscribed = true;
    state->subscribed_time_ms = 0;
    if (_has_clock(kii)) {
        state->subscribed_since_ms = kii->_system->ops->monotonic_ms(kii->_system);
    }
    task_info->task_state = KII_MQTT_ST_RECV_READY;
}

void _mqtt_state_recv_ready(mqtt_state_t* state)
{
    kii_t* kii = state->kii;
    if (_publish_take(kii)) {
        state->info.task_state = KII_MQTT_ST_SEND_PUBLISH;
        return;
    }
    // Where a message can be given, the client is asked to wait a turn at a
    // time, and the message is sent at the end of the turn. Otherwise it
    // waits as long as it does, as kmqtt does as long as its receive does.
    const uint32_t timeout_ms = kii->_mqtt_lock != NULL ?
        KII_MQTT_RECV_WAIT_TURN_MS : UINT32_MAX;
    ebisu_mqtt_handler_t handler;
    _handler(state, &handler);
    ebisu_mqtt_status_t status;
    state->dropped = false;
    ebisu_mqtt_code_t res = _client(kii)->ops->wait(_client(kii), timeout_ms, &handler, &status);
    // For a system without a monotonic clock: the client says how long it
    // waited, which may be longer than asked, as kmqtt's receive timeout is.
    state->subscribed_time_ms = _add_ms(state->subscribed_time_ms, status.waited_ms);
    if (res != EBISU_MQTT_OK) {
        _lost(state, res, &status);
        return;
    }
    if (state->dropped) {
        _delay_ms(kii, WAIT_MS);
        state->subscribed_time_ms = _add_ms(state->subscribed_time_ms, WAIT_MS);
    }
}

void _mqtt_state_send_publish(mqtt_state_t* state)
{
    kii_t* kii = state->kii;
    // Taken by _publish_take(), so its caller waits, and leaves the message as
    // it is, while it is sent.
    const kii_mqtt_message_t* pub = &kii->_mqtt_pub;
    ebisu_mqtt_message_t message;
    message.topic = pub->topic;
    message.topic_length = pub->topic_length;
    message.payload = pub->payload;
    message.payload_length = pub->payload_length;
    message.qos = pub->qos == KII_MQTT_QOS_1 ? 1 : 0;
    message.retain = pub->retain;
    message.dup = pub->dup;
    message.packet_id = pub->packet_id;
    uint16_t packet_id = 0;
    ebisu_mqtt_status_t status;
    const ebisu_mqtt_code_t res = _client(kii)->ops->publish(_client(kii), &message,
            &packet_id, &status);
    const bool qos1 = pub->qos == KII_MQTT_QOS_1;
    const bool lost = res != EBISU_MQTT_OK && res != EBISU_MQTT_ERR_FAIL &&
        res != EBISU_MQTT_ERR_TOO_LARGE_DATA;
    _pub_lock(kii);
    if (res == EBISU_MQTT_OK && qos1) {
        kii->_mqtt_pub.packet_id = packet_id;
        kii->_mqtt_pub_state = KII_MQTT_PUB_AWAITING_PUBACK;
    } else if (qos1 && lost) {
        // Part of it may have reached the broker: send it again, as MQTT has
        // a client do, on the next connection, with the packet identifier it
        // had, if it was given one.
        kii->_mqtt_pub.packet_id = packet_id;
        kii->_mqtt_pub.dup = packet_id != 0;
        kii->_mqtt_pub_state = KII_MQTT_PUB_QUEUED;
    } else {
        kii->_mqtt_pub_result = res == EBISU_MQTT_OK ? KII_ERR_OK :
            (lost ? KII_ERR_SOCK_SEND : KII_ERR_FAIL);
        kii->_mqtt_pub_state = KII_MQTT_PUB_DONE;
    }
    _pub_unlock(kii);
    if (lost) {
        _lost(state, res, &status);
        return;
    }
    state->info.task_state = KII_MQTT_ST_RECV_READY;
}

void _mqtt_state_reconnect(mqtt_state_t* state)
{
    kii_t* kii = state->kii;
    // On a connection the broker accepted, kmqtt says DISCONNECT, as after a
    // subscription refused; on one lost, it only closes it.
    _client(kii)->ops->disconnect(_client(kii));
    state->connected = false;
    if (state->subscribed && _subscribed_ms(state) >= RETRY_RESET_MS) {
        state->retry_wait_ms = RETRY_WAIT_MIN_MS;
    }
    state->subscribed = false;
    _schedule_retry(state);
    state->info.task_state = KII_MQTT_ST_SOCK_CONNECT;
}

const MQTT_STATE_HANDLER mqtt_state_handlers[] = {
    _mqtt_state_install_push,
    _mqtt_state_get_endpoint,
    _mqtt_state_sock_connect,
    // SEND_CONNECT and RECV_CONNACK, no longer entered: the client's connect.
    _mqtt_state_sock_connect,
    _mqtt_state_sock_connect,
    // SEND_SUBSCRIBE, no longer entered: the client's subscribe.
    _mqtt_state_recv_suback,
    _mqtt_state_recv_suback,
    _mqtt_state_recv_ready,
    // RECV_MSG and SEND_PINGREQ, no longer entered: the client's wait.
    _mqtt_state_recv_ready,
    _mqtt_state_recv_ready,
    _mqtt_state_send_publish,
    _mqtt_state_reconnect,
};
/* A handler for each state below KII_MQTT_ST_ERR_EXIT. */
typedef char mqtt_state_handlers_has_each[
    sizeof(mqtt_state_handlers) / sizeof(mqtt_state_handlers[0]) == KII_MQTT_ST_ERR_EXIT ? 1 : -1];

void* mqtt_start_task(void* sdata)
{
    kii_t* kii = (kii_t*)sdata;
    mqtt_state_t state;
    _init_mqtt_state(kii, &state);

    while(state.info.task_state < KII_MQTT_ST_ERR_EXIT) {
        if (kii->_cb_task_continue != NULL) {
            bool cont = kii->_cb_task_continue(&state.info, kii->_task_continue_data);
            if (!cont) {
                state.info.task_state = KII_MQTT_ST_DISCONTINUED;
                break;
            }
        }
        if (state.wait_left_ms > 0) {
            // A second at a time, so that the application can stop the task
            // however long the wait.
            uint32_t wait_ms = state.wait_left_ms < WAIT_MS ? state.wait_left_ms : WAIT_MS;
            _delay_ms(kii, wait_ms);
            state.wait_left_ms -= wait_ms;
            continue;
        }
        mqtt_state_handlers[state.info.task_state](&state);
    }
    // Discontinued, or exiting on an error, with a connection open: end it, as
    // nothing else will. On a connection the broker accepted, the client says
    // DISCONNECT, which tells it the client is leaving rather than lost.
    if (state.connected) {
        _client(kii)->ops->disconnect(_client(kii));
        state.connected = false;
    }
    // The task's copy of the endpoint, with its credentials.
    ebisu_secure_zero(&state.endpoint, sizeof(state.endpoint));
    // Before the callback, which may start the task again.
    _publish_close(kii);
    kii->_push_task_running = false;
    if (kii->_cb_task_exit != NULL) {
        kii->_cb_task_exit(&state.info, kii->_task_exit_data);
    }
    return NULL;
}

// How long kii_mqtt_publish() has waited: by the monotonic clock if the system
// has one, or by adding up its waits.
typedef struct {
    uint64_t start_ms;
    uint64_t waited_ms;
} publish_wait_t;

static uint64_t _publish_waited_ms(const kii_t* kii, const publish_wait_t* wait)
{
    if (_has_clock(kii)) {
        return kii->_system->ops->monotonic_ms(kii->_system) - wait->start_ms;
    }
    return wait->waited_ms;
}

static void _publish_wait(kii_t* kii, publish_wait_t* wait)
{
    _delay_ms(kii, PUBLISH_POLL_MS);
    wait->waited_ms += PUBLISH_POLL_MS;
}

kii_code_t kii_mqtt_publish(
        kii_t* kii,
        const char* topic,
        const char* payload,
        size_t payload_length,
        kii_mqtt_qos_t qos,
        bool retain,
        uint32_t timeout_ms)
{
    if (kii->_mqtt_lock == NULL || kii->_system == NULL ||
            kii->_system->ops->delay_ms == NULL) {
        return KII_ERR_FAIL;
    }
    if ((qos != KII_MQTT_QOS_0 && qos != KII_MQTT_QOS_1) || topic == NULL ||
            (payload == NULL && payload_length > 0)) {
        return KII_ERR_FAIL;
    }
    const size_t topic_length = strlen(topic);
    if (topic_length > 65535) {
        return KII_ERR_TOO_LARGE_DATA;
    }
    if (!ebisu_mqtt_is_topic_name(topic, topic_length)) {
        return KII_ERR_FAIL;
    }
    // The topic's length, the topic and, at QoS 1, the packet identifier come
    // before the payload, in the remaining length.
    const size_t id_size = qos == KII_MQTT_QOS_1 ? 2 : 0;
    if (payload_length > MQTT_REMAINING_LENGTH_MAX - 2 - topic_length - id_size) {
        return KII_ERR_TOO_LARGE_DATA;
    }

    publish_wait_t wait;
    wait.start_ms = _has_clock(kii) ? kii->_system->ops->monotonic_ms(kii->_system) : 0;
    wait.waited_ms = 0;
    // Gives the task the message, once the one before is done with.
    for (;;) {
        _pub_lock(kii);
        if (!kii->_mqtt_pub_open) {
            _pub_unlock(kii);
            return KII_ERR_FAIL;
        }
        if (kii->_mqtt_pub_state == KII_MQTT_PUB_FREE) {
            kii_mqtt_message_t* message = &kii->_mqtt_pub;
            message->topic = topic;
            message->topic_length = topic_length;
            message->payload = payload;
            message->payload_length = payload_length;
            message->qos = qos;
            message->retain = retain;
            message->dup = false;
            // The MQTT client gives one at QoS 1, as the task sends it.
            message->packet_id = 0;
            kii->_mqtt_pub_state = KII_MQTT_PUB_QUEUED;
            _pub_unlock(kii);
            break;
        }
        _pub_unlock(kii);
        if (_publish_waited_ms(kii, &wait) >= timeout_ms) {
            return KII_ERR_TIMEOUT;
        }
        _publish_wait(kii, &wait);
    }
    // Waits for the task to be done with it.
    for (;;) {
        const bool timed_out = _publish_waited_ms(kii, &wait) >= timeout_ms;
        _pub_lock(kii);
        const uint8_t pub_state = kii->_mqtt_pub_state;
        if (pub_state == KII_MQTT_PUB_DONE ||
                (timed_out && pub_state == KII_MQTT_PUB_QUEUED)) {
            const kii_code_t res = pub_state == KII_MQTT_PUB_DONE ?
                kii->_mqtt_pub_result : KII_ERR_TIMEOUT;
            kii->_mqtt_pub_state = KII_MQTT_PUB_FREE;
            kii->_mqtt_pub.topic = NULL;
            kii->_mqtt_pub.payload = NULL;
            _pub_unlock(kii);
            return res;
        }
        if (timed_out && pub_state == KII_MQTT_PUB_AWAITING_PUBACK) {
            // Done with: the next message doesn't wait for a PUBACK that may
            // never come. If it does come, on this connection, the MQTT client
            // takes it, as it does that of a message given since.
            const uint16_t id = kii->_mqtt_pub.packet_id;
            kii->_mqtt_pub_state = KII_MQTT_PUB_FREE;
            kii->_mqtt_pub.topic = NULL;
            kii->_mqtt_pub.payload = NULL;
            _pub_unlock(kii);
            // Only logged, and built without logging, not at all.
            (void)id;
            _kii_log(kii, EBISU_LOG_WARNING,
                    "no PUBACK of message %u within %lu ms: kii_mqtt_publish() stops "
                    "waiting for it. The broker may have it.",
                    (unsigned)id, (unsigned long)timeout_ms);
            return KII_ERR_TIMEOUT;
        }
        // Being sent, which reads topic and payload, or not yet timed out.
        _pub_unlock(kii);
        _publish_wait(kii, &wait);
    }
}

/* vim:set ts=4 sts=4 sw=4 et fenc=UTF-8 ff=unix: */
