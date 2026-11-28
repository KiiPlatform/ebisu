#ifndef KII_MQTT_TASK_H
#define KII_MQTT_TASK_H

#ifdef __cplusplus
extern "C"
{
#endif

#include "kii.h"

/* What the push task keeps between its states. What is MQTT's own, the
 * connection, the keep-alive and the packets, is the MQTT client's, which the
 * task drives. */
typedef struct {
    kii_t* kii;
    kii_installation_id_t ins_id;
    kii_mqtt_endpoint_t endpoint;
    kii_mqtt_task_info_t info;
    /** \private
     * Whether the MQTT client may have a connection open: from a connect
     * until it is lost or ended, so that the task ends it on its way out.
     */
    bool connected;
    /** \private
     * How long the wait before the next attempt to reach the cloud is based
     * on, in milliseconds. It doubles with each failure, until a connection
     * has stayed subscribed for a while.
     */
    uint32_t retry_wait_ms;
    /** \private
     * What is left of the wait, in milliseconds. The task checks whether to
     * continue during it.
     */
    uint32_t wait_left_ms;
    /** \private
     * Attempts in a row to connect to the broker that have failed.
     */
    uint32_t connect_failures;
    /** \private
     * Whether the connection is subscribed: from a SUBACK that grants the
     * subscription until the connection is lost.
     */
    bool subscribed;
    /** \private
     * How long it has been subscribed, in milliseconds, as estimated by
     * adding up how long the client says each wait took. Used when the system
     * has no monotonic clock.
     */
    uint32_t subscribed_time_ms;
    /** \private
     * When it was subscribed, by the system's monotonic clock, if it has one.
     */
    uint64_t subscribed_since_ms;
    /** \private
     * Whether the client dropped a message, too large, in the wait just
     * ended, after which the task waits before going on.
     */
    bool dropped;
} mqtt_state_t;

/* Where the message kii_mqtt_publish() gave the task is, in
 * kii_t::_mqtt_pub_state. The lock set by kii_set_mqtt_lock() guards it, and
 * the message. */
enum {
    /* There is none: a call may give one. */
    KII_MQTT_PUB_FREE,
    /* Given, and waiting for the task to send it, or to send it again. */
    KII_MQTT_PUB_QUEUED,
    /* Being sent: the task reads its topic and payload, so the caller waits,
     * even once its timeout has run out. */
    KII_MQTT_PUB_SENDING,
    /* Sent at QoS 1, and waiting for its PUBACK. */
    KII_MQTT_PUB_AWAITING_PUBACK,
    /* Done, with kii_t::_mqtt_pub_result for its caller, which frees it. */
    KII_MQTT_PUB_DONE
};

/* Opens or closes the task to kii_mqtt_publish(), as it is started or fails to
 * be. */
void _kii_mqtt_publish_open(kii_t* kii, bool open);

void _init_mqtt_state(kii_t* kii, mqtt_state_t* state);

/* Whether each string of endpoint is terminated within its array. */
bool _kii_mqtt_endpoint_terminated(const kii_mqtt_endpoint_t* endpoint);

typedef void (*MQTT_STATE_HANDLER)(mqtt_state_t* state);

/* The task's states, each a step of it. Connecting, CONNECT and CONNACK are
 * the MQTT client's connect, in SOCK_CONNECT; SUBSCRIBE and SUBACK its
 * subscribe, in RECV_SUBACK; and receiving, PINGREQ and acknowledging its
 * wait, in RECV_READY. */
void _mqtt_state_install_push(mqtt_state_t* state);
void _mqtt_state_get_endpoint(mqtt_state_t* state);
void _mqtt_state_sock_connect(mqtt_state_t* state);
void _mqtt_state_recv_suback(mqtt_state_t* state);
void _mqtt_state_recv_ready(mqtt_state_t* state);
void _mqtt_state_send_publish(mqtt_state_t* state);
void _mqtt_state_reconnect(mqtt_state_t* state);

/* The handler of each state below KII_MQTT_ST_ERR_EXIT, by its value. */
extern const MQTT_STATE_HANDLER mqtt_state_handlers[];

void* mqtt_start_task(void* sdata);

#ifdef __cplusplus
}
#endif

#endif
/* vim:set ts=4 sts=4 sw=4 et fenc=UTF-8 ff=unix: */
