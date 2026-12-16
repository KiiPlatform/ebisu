/* An MQTT client over Zephyr's MQTT library, which is its custom transport. */

#include "ebisu_zephyr_mqtt.h"
#include "ebisu_zephyr_impl.h"

#include <ebisu_object.h>

#include <errno.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/net/mqtt.h>
#include <zephyr/net/socket.h>
#include <zephyr/version.h>

#if !defined(CONFIG_MQTT_LIB_CUSTOM_TRANSPORT)
#error "ebisu_zephyr_mqtt_t is the MQTT library's custom transport: set CONFIG_MQTT_LIB_CUSTOM_TRANSPORT."
#endif

/* mqtt_disconnect() takes MQTT 5's parameters from 4.2 on. */
#if defined(ZEPHYR_VERSION_CODE) && ZEPHYR_VERSION_CODE >= ZEPHYR_VERSION(4, 2, 0)
#define DISCONNECT(client) mqtt_disconnect((client), NULL)
#else
#define DISCONNECT(client) mqtt_disconnect(client)
#endif

/* What an operation is at, which the MQTT library's events tell. */
typedef struct op_t {
    const ebisu_mqtt_handler_t* handler;
    ebisu_mqtt_status_t* status;
    /* What an event found wrong, which ends the operation, or EBISU_MQTT_OK;
       and whether the connection is to be ended for it. */
    ebisu_mqtt_code_t error;
    bool abort;
    /* Whether a packet was handled whole. */
    bool packet;
    bool connack;
    /* The SUBACK waited for: its packet identifier, and where it goes. */
    bool suback_pending;
    uint16_t suback_id;
    uint8_t* granted;
    size_t count;
    /* Why the transport failed: connecting, or an errno of sending. */
    bool connect_failed;
    int send_error;
} op_t;

/* The MQTT library's custom transport, as its private mqtt_transport.h
   declares it. */
int mqtt_client_custom_transport_connect(struct mqtt_client* client);
int mqtt_client_custom_transport_write(struct mqtt_client* client, const uint8_t* data,
        uint32_t datalen);
int mqtt_client_custom_transport_write_msg(struct mqtt_client* client,
        const ebisu_z_msghdr_t* message);
int mqtt_client_custom_transport_read(struct mqtt_client* client, uint8_t* data,
        uint32_t buflen, bool shall_block);
int mqtt_client_custom_transport_disconnect(struct mqtt_client* client);

static ebisu_zephyr_mqtt_t* mqtt_of(struct mqtt_client* client)
{
    return (ebisu_zephyr_mqtt_t*)client->transport.custom_transport_data;
}

int mqtt_client_custom_transport_connect(struct mqtt_client* client)
{
    ebisu_zephyr_mqtt_t* mqtt = mqtt_of(client);
    op_t* op = (op_t*)mqtt->_at;
    ebisu_z_connect_t c;
    ebisu_sock_error_t error = EBISU_SOCK_ERROR_NONE;
    long detail = 0;
    memset(&c, 0, sizeof(c));
    c.tls = mqtt->_use_tls ? mqtt->_tls : NULL;
    c.to_send = mqtt->_to_send;
    c.to_connect = mqtt->_to_connect;
    c.logger = mqtt->_logger;
    mqtt->_socket = ebisu_z_connect(&c, mqtt->_host, mqtt->_port, &error, &detail);
    if (mqtt->_socket < 0) {
        if (op != NULL) {
            op->connect_failed = true;
            op->status->sock_error = error;
            op->status->sock_error_detail = detail;
        }
        return -ECONNREFUSED;
    }
    return 0;
}

static void send_failed(ebisu_zephyr_mqtt_t* mqtt, int err)
{
    op_t* op = (op_t*)mqtt->_at;
    if (op != NULL && op->send_error == 0) {
        op->send_error = err;
    }
}

int mqtt_client_custom_transport_write(struct mqtt_client* client, const uint8_t* data,
        uint32_t datalen)
{
    ebisu_zephyr_mqtt_t* mqtt = mqtt_of(client);
    uint32_t offset = 0;
    while (offset < datalen) {
        ssize_t ret = zsock_send(mqtt->_socket, data + offset, datalen - offset, 0);
        if (ret < 0) {
            int err = errno;
            send_failed(mqtt, err);
            return -err;
        }
        offset += (uint32_t)ret;
    }
    return 0;
}

/* As the MQTT library's own TCP transport sends it: what is left after a
   partial send, the I/O vectors moved on. */
int mqtt_client_custom_transport_write_msg(struct mqtt_client* client,
        const ebisu_z_msghdr_t* message)
{
    ebisu_zephyr_mqtt_t* mqtt = mqtt_of(client);
    size_t offset = 0;
    size_t total = 0;
    for (size_t i = 0; i < message->msg_iovlen; ++i) {
        total += message->msg_iov[i].iov_len;
    }
    while (offset < total) {
        ssize_t ret = zsock_sendmsg(mqtt->_socket, message, 0);
        size_t moved;
        if (ret < 0) {
            int err = errno;
            send_failed(mqtt, err);
            return -err;
        }
        offset += (size_t)ret;
        moved = (size_t)ret;
        for (size_t i = 0; i < message->msg_iovlen && offset < total; ++i) {
            if (moved < message->msg_iov[i].iov_len) {
                message->msg_iov[i].iov_len -= moved;
                message->msg_iov[i].iov_base = (uint8_t*)message->msg_iov[i].iov_base + moved;
                break;
            }
            moved -= message->msg_iov[i].iov_len;
            message->msg_iov[i].iov_len = 0;
        }
    }
    return 0;
}

int mqtt_client_custom_transport_read(struct mqtt_client* client, uint8_t* data,
        uint32_t buflen, bool shall_block)
{
    ebisu_zephyr_mqtt_t* mqtt = mqtt_of(client);
    ssize_t ret = zsock_recv(mqtt->_socket, data, buflen, shall_block ? 0 : ZSOCK_MSG_DONTWAIT);
    return ret < 0 ? -errno : (int)ret;
}

int mqtt_client_custom_transport_disconnect(struct mqtt_client* client)
{
    ebisu_zephyr_mqtt_t* mqtt = mqtt_of(client);
    if (mqtt->_socket >= 0) {
        (void)zsock_close(mqtt->_socket);
        mqtt->_socket = -1;
    }
    mqtt->_connected = false;
    return 0;
}

/* Reads length bytes of a message's payload, waiting for each part no
   longer than the receive timeout. Whether it did. */
static bool read_payload(ebisu_zephyr_mqtt_t* mqtt, op_t* op, char* into, size_t length,
        size_t room)
{
    size_t left = length;
    while (left > 0) {
        size_t part = left < room ? left : room;
        int ret = mqtt_read_publish_payload(&mqtt->_client, into, part);
        if (ret == -EAGAIN) {
            int ready = ebisu_z_wait(mqtt->_socket, false,
                    mqtt->_to_recv != 0 ? (int64_t)mqtt->_to_recv * 1000 : -1);
            if (ready <= 0) {
                op->status->sock_error = ready == 0 ? EBISU_SOCK_ERROR_TIMEOUT :
                    ebisu_z_io_error(errno);
                op->status->sock_error_detail = ready == 0 ? 0 : errno;
                op->error = EBISU_MQTT_ERR_RECV;
                op->abort = true;
                return false;
            }
            continue;
        }
        if (ret <= 0) {
            /* The MQTT library has ended the connection. */
            op->status->sock_error = ebisu_z_io_error(-ret);
            op->status->sock_error_detail = -ret;
            op->error = EBISU_MQTT_ERR_RECV;
            return false;
        }
        left -= (size_t)ret;
        /* Into the same room, for a message dropped. */
        if (room >= length) {
            into += ret;
        }
    }
    return true;
}

static void on_publish(ebisu_zephyr_mqtt_t* mqtt, op_t* op, const struct mqtt_publish_param* p)
{
    const struct mqtt_utf8* topic = &p->message.topic.topic;
    size_t payload_length = p->message.payload.len;
    uint8_t qos = p->message.topic.qos;
    /* The message's length after its fixed header, as on_dropped has it. */
    size_t length = 2 + topic->size + (qos > 0 ? 2 : 0) + payload_length;
    bool fits = mqtt->_message_size > topic->size &&
        payload_length <= mqtt->_message_size - topic->size - 1;
    op->packet = true;
    if (qos > 1) {
        /* Not asked for: no subscription is at QoS 2. */
        op->error = EBISU_MQTT_ERR_PROTOCOL;
        op->abort = true;
        return;
    }
    if (!ebisu_mqtt_is_topic_name((const char*)topic->utf8, topic->size)) {
        op->error = EBISU_MQTT_ERR_MALFORMED;
        op->abort = true;
        return;
    }
    if (fits) {
        ebisu_mqtt_message_t message;
        char* payload = mqtt->_message + topic->size + 1;
        memcpy(mqtt->_message, topic->utf8, topic->size);
        mqtt->_message[topic->size] = '\0';
        if (!read_payload(mqtt, op, payload, payload_length, payload_length)) {
            return;
        }
        memset(&message, 0, sizeof(message));
        message.topic = mqtt->_message;
        message.topic_length = topic->size;
        message.payload = payload;
        message.payload_length = payload_length;
        message.qos = qos;
        message.retain = p->retain_flag != 0;
        message.dup = p->dup_flag != 0;
        message.packet_id = p->message_id;
        if (op->handler != NULL) {
            op->handler->on_message(&message, op->handler->userdata);
        }
    } else {
        if (!read_payload(mqtt, op, mqtt->_message, payload_length, mqtt->_message_size)) {
            return;
        }
        ebisu_z_log(mqtt->_logger, EBISU_LOG_ERROR,
                "dropped a message of %zu bytes, longer than the buffer's %zu", length,
                mqtt->_message_size);
        if (op->handler != NULL && op->handler->on_dropped != NULL) {
            op->handler->on_dropped(length, op->handler->userdata);
        }
    }
    if (qos == 1) {
        struct mqtt_puback_param ack;
        memset(&ack, 0, sizeof(ack));
        ack.message_id = p->message_id;
        if (mqtt_publish_qos1_ack(&mqtt->_client, &ack) < 0) {
            op->status->sock_error = ebisu_z_io_error(op->send_error);
            op->status->sock_error_detail = op->send_error;
            op->error = EBISU_MQTT_ERR_SEND;
        }
    }
}

static void on_suback(op_t* op, const struct mqtt_suback_param* p)
{
    if (!op->suback_pending || p->message_id != op->suback_id ||
            p->return_codes.len != op->count) {
        /* Of no SUBSCRIBE sent, or not of each of its filters. */
        op->error = EBISU_MQTT_ERR_PROTOCOL;
        op->abort = true;
        return;
    }
    memcpy(op->granted, p->return_codes.data, op->count);
    op->suback_pending = false;
}

static void on_event(struct mqtt_client* client, const struct mqtt_evt* evt)
{
    ebisu_zephyr_mqtt_t* mqtt = mqtt_of(client);
    op_t* op = (op_t*)mqtt->_at;
    if (evt->type == MQTT_EVT_DISCONNECT) {
        mqtt->_connected = false;
        return;
    }
    if (op == NULL || op->error != EBISU_MQTT_OK) {
        return;
    }
    switch (evt->type) {
        case MQTT_EVT_CONNACK:
            op->packet = true;
            op->connack = true;
            if (evt->result >= 0) {
                op->status->connack = evt->param.connack.return_code;
                op->status->session_present = evt->param.connack.session_present_flag != 0;
            } else {
                op->error = EBISU_MQTT_ERR_PROTOCOL;
            }
            break;
        case MQTT_EVT_PUBLISH:
            if (evt->result != 0) {
                op->error = EBISU_MQTT_ERR_MALFORMED;
                op->abort = true;
            } else {
                on_publish(mqtt, op, &evt->param.publish);
            }
            break;
        case MQTT_EVT_PUBACK:
            op->packet = true;
            if (evt->result == 0 && op->handler != NULL) {
                op->handler->on_puback(evt->param.puback.message_id, op->handler->userdata);
            }
            break;
        case MQTT_EVT_SUBACK:
            op->packet = true;
            on_suback(op, &evt->param.suback);
            break;
        default:
            op->packet = true;
            break;
    }
}

/* The connection's end, by the client. */
static void abort_connection(ebisu_zephyr_mqtt_t* mqtt)
{
    if (mqtt->_socket >= 0) {
        (void)mqtt_abort(&mqtt->_client);
    }
    /* Should the MQTT library have taken it for closed already. */
    (void)mqtt_client_custom_transport_disconnect(&mqtt->_client);
}

/* What mqtt_input()'s failure was, the MQTT library having ended the
   connection. */
static ebisu_mqtt_code_t input_failure(ebisu_zephyr_mqtt_t* mqtt, op_t* op, int ret)
{
    abort_connection(mqtt);
    if (ret == -ENOTCONN) {
        return EBISU_MQTT_ERR_CLOSED;
    }
    if (ret == -EINVAL || ret == -EBADMSG) {
        return EBISU_MQTT_ERR_MALFORMED;
    }
    op->status->sock_error = ebisu_z_io_error(-ret);
    op->status->sock_error_detail = -ret;
    ebisu_z_log(mqtt->_logger, EBISU_LOG_ERROR, "failed to receive from the broker: %d", ret);
    return EBISU_MQTT_ERR_RECV;
}

/* Handles a packet the broker sent, once the socket is readable. */
static ebisu_mqtt_code_t input(ebisu_zephyr_mqtt_t* mqtt, op_t* op)
{
    int ret = mqtt_input(&mqtt->_client);
    if (op->error != EBISU_MQTT_OK) {
        if (op->abort) {
            abort_connection(mqtt);
        }
        return op->error;
    }
    if (ret == -ECONNREFUSED && op->connack) {
        /* CONNACK refused, which ended the connection: for connect to say. */
        return EBISU_MQTT_OK;
    }
    if (ret < 0) {
        return input_failure(mqtt, op, ret);
    }
    return EBISU_MQTT_OK;
}

/* Handles what the broker sends until done says the operation is, waiting
   for each part no longer than the receive timeout. */
static ebisu_mqtt_code_t input_until(ebisu_zephyr_mqtt_t* mqtt, op_t* op,
        bool (*done)(const op_t*))
{
    while (!done(op)) {
        ebisu_mqtt_code_t code;
        int ready;
        if (mqtt->_socket < 0) {
            return EBISU_MQTT_ERR_CLOSED;
        }
        ready = ebisu_z_wait(mqtt->_socket, false,
                mqtt->_to_recv != 0 ? (int64_t)mqtt->_to_recv * 1000 : -1);
        if (ready <= 0) {
            op->status->sock_error = ready == 0 ? EBISU_SOCK_ERROR_TIMEOUT :
                ebisu_z_io_error(errno);
            op->status->sock_error_detail = ready == 0 ? 0 : errno;
            abort_connection(mqtt);
            return EBISU_MQTT_ERR_RECV;
        }
        code = input(mqtt, op);
        if (code != EBISU_MQTT_OK) {
            return code;
        }
    }
    return EBISU_MQTT_OK;
}

static bool connack_came(const op_t* op)
{
    return op->connack;
}

static bool suback_came(const op_t* op)
{
    return !op->suback_pending;
}

static void op_begin(ebisu_zephyr_mqtt_t* mqtt, op_t* op, const ebisu_mqtt_handler_t* handler,
        ebisu_mqtt_status_t* status)
{
    memset(op, 0, sizeof(*op));
    memset(status, 0, sizeof(*status));
    status->connack = -1;
    op->handler = handler;
    op->status = status;
    mqtt->_at = op;
}

static uint16_t next_id(ebisu_zephyr_mqtt_t* mqtt)
{
    if (++mqtt->_next_id == 0) {
        mqtt->_next_id = 1;
    }
    return mqtt->_next_id;
}

/* What sending's failure was. */
static ebisu_mqtt_code_t send_failure(ebisu_zephyr_mqtt_t* mqtt, op_t* op, int ret)
{
    if (ret == -ENOMEM) {
        /* Longer than tx: nothing was sent. */
        return EBISU_MQTT_ERR_TOO_LARGE_DATA;
    }
    if (ret == -ENOTCONN) {
        return EBISU_MQTT_ERR_FAIL;
    }
    op->status->sock_error = ebisu_z_io_error(op->send_error != 0 ? op->send_error : -ret);
    op->status->sock_error_detail = op->send_error != 0 ? op->send_error : -ret;
    ebisu_z_log(mqtt->_logger, EBISU_LOG_ERROR, "failed to send to the broker: %d", ret);
    abort_connection(mqtt);
    return EBISU_MQTT_ERR_SEND;
}

static ebisu_mqtt_code_t do_connect(ebisu_zephyr_mqtt_t* mqtt,
        const ebisu_mqtt_connect_t* connect, op_t* op)
{
    struct mqtt_client* client = &mqtt->_client;
    ebisu_mqtt_code_t code;
    int ret;
    if (mqtt->_socket >= 0 || connect->host == NULL || connect->client_id == NULL ||
            (connect->version != EBISU_MQTT_VERSION_3_1 &&
             connect->version != EBISU_MQTT_VERSION_3_1_1) ||
            (connect->tls && mqtt->_tls == NULL) ||
            (connect->will != NULL && (connect->will->qos > 1 ||
                !ebisu_mqtt_is_topic_name(connect->will->topic, connect->will->topic_length)))) {
        return EBISU_MQTT_ERR_FAIL;
    }
    mqtt_client_init(client);
    client->client_id.utf8 = (const uint8_t*)connect->client_id;
    client->client_id.size = (uint32_t)strlen(connect->client_id);
    if (connect->username != NULL) {
        mqtt->_username.utf8 = (const uint8_t*)connect->username;
        mqtt->_username.size = (uint32_t)strlen(connect->username);
        client->user_name = &mqtt->_username;
    }
    if (connect->password != NULL) {
        mqtt->_password.utf8 = (const uint8_t*)connect->password;
        mqtt->_password.size = (uint32_t)strlen(connect->password);
        client->password = &mqtt->_password;
    }
    if (connect->will != NULL) {
        memset(&mqtt->_will_topic, 0, sizeof(mqtt->_will_topic));
        mqtt->_will_topic.topic.utf8 = (const uint8_t*)connect->will->topic;
        mqtt->_will_topic.topic.size = (uint32_t)connect->will->topic_length;
        mqtt->_will_topic.qos = connect->will->qos;
        mqtt->_will_message.utf8 = (const uint8_t*)connect->will->payload;
        mqtt->_will_message.size = (uint32_t)connect->will->payload_length;
        client->will_topic = &mqtt->_will_topic;
        client->will_message = &mqtt->_will_message;
        client->will_retain = connect->will->retain ? 1 : 0;
    }
    client->keepalive = connect->keep_alive_sec;
    client->clean_session = connect->clean_session ? 1 : 0;
    client->protocol_version = (uint8_t)connect->version;
    client->evt_cb = on_event;
    client->rx_buf = mqtt->_rx;
    client->rx_buf_size = (uint32_t)mqtt->_rx_size;
    client->tx_buf = mqtt->_tx;
    client->tx_buf_size = (uint32_t)mqtt->_tx_size;
    client->transport.type = MQTT_TRANSPORT_CUSTOM;
    client->transport.custom_transport_data = mqtt;
    mqtt->_host = connect->host;
    mqtt->_port = connect->port;
    mqtt->_use_tls = connect->tls;
    ret = mqtt_connect(client);
    if (ret < 0) {
        if (op->connect_failed) {
            return EBISU_MQTT_ERR_CONNECT;
        }
        return send_failure(mqtt, op, ret);
    }
    code = input_until(mqtt, op, connack_came);
    if (code != EBISU_MQTT_OK) {
        return code;
    }
    if (op->status->connack != 0) {
        /* The MQTT library has ended the connection. */
        abort_connection(mqtt);
        return EBISU_MQTT_ERR_REFUSED;
    }
    mqtt->_connected = true;
    return EBISU_MQTT_OK;
}

static ebisu_mqtt_code_t mqtt_connect_op(ebisu_mqtt_t* self, const ebisu_mqtt_connect_t* connect,
        ebisu_mqtt_status_t* out_status)
{
    ebisu_zephyr_mqtt_t* mqtt = EBISU_CONTAINER_OF(self, ebisu_zephyr_mqtt_t, base);
    ebisu_mqtt_status_t status;
    ebisu_mqtt_code_t code;
    op_t op;
    op_begin(mqtt, &op, NULL, out_status != NULL ? out_status : &status);
    code = do_connect(mqtt, connect, &op);
    mqtt->_at = NULL;
    return code;
}

static ebisu_mqtt_code_t mqtt_subscribe_op(ebisu_mqtt_t* self,
        const ebisu_mqtt_subscription_t* subscriptions, size_t count,
        const ebisu_mqtt_handler_t* handler, uint8_t* out_granted,
        ebisu_mqtt_status_t* out_status)
{
    ebisu_zephyr_mqtt_t* mqtt = EBISU_CONTAINER_OF(self, ebisu_zephyr_mqtt_t, base);
    struct mqtt_topic topics[EBISU_ZEPHYR_MQTT_MAX_SUBSCRIPTIONS];
    struct mqtt_subscription_list list;
    ebisu_mqtt_status_t status;
    ebisu_mqtt_code_t code = EBISU_MQTT_OK;
    op_t op;
    int ret;
    op_begin(mqtt, &op, handler, out_status != NULL ? out_status : &status);
    if (!mqtt->_connected || count == 0 || count > EBISU_ZEPHYR_MQTT_MAX_SUBSCRIPTIONS) {
        mqtt->_at = NULL;
        return EBISU_MQTT_ERR_FAIL;
    }
    memset(topics, 0, sizeof(topics));
    for (size_t i = 0; i < count; ++i) {
        if (subscriptions[i].topic == NULL || subscriptions[i].topic[0] == '\0' ||
                subscriptions[i].qos > 1) {
            mqtt->_at = NULL;
            return EBISU_MQTT_ERR_FAIL;
        }
        topics[i].topic.utf8 = (const uint8_t*)subscriptions[i].topic;
        topics[i].topic.size = (uint32_t)strlen(subscriptions[i].topic);
        topics[i].qos = subscriptions[i].qos;
    }
    memset(&list, 0, sizeof(list));
    list.list = topics;
    list.list_count = (uint16_t)count;
    list.message_id = next_id(mqtt);
    op.suback_pending = true;
    op.suback_id = list.message_id;
    op.granted = out_granted;
    op.count = count;
    ret = mqtt_subscribe(&mqtt->_client, &list);
    if (ret < 0) {
        code = send_failure(mqtt, &op, ret);
    } else {
        code = input_until(mqtt, &op, suback_came);
    }
    mqtt->_at = NULL;
    return code;
}

static ebisu_mqtt_code_t mqtt_publish_op(ebisu_mqtt_t* self, const ebisu_mqtt_message_t* message,
        uint16_t* out_packet_id, ebisu_mqtt_status_t* out_status)
{
    ebisu_zephyr_mqtt_t* mqtt = EBISU_CONTAINER_OF(self, ebisu_zephyr_mqtt_t, base);
    struct mqtt_publish_param param;
    ebisu_mqtt_status_t status;
    ebisu_mqtt_code_t code = EBISU_MQTT_OK;
    uint16_t id = 0;
    op_t op;
    int ret;
    op_begin(mqtt, &op, NULL, out_status != NULL ? out_status : &status);
    if (out_packet_id != NULL) {
        *out_packet_id = 0;
    }
    if (!mqtt->_connected || message->qos > 1 ||
            !ebisu_mqtt_is_topic_name(message->topic, message->topic_length)) {
        mqtt->_at = NULL;
        return EBISU_MQTT_ERR_FAIL;
    }
    if (message->qos == 1) {
        id = message->packet_id != 0 ? message->packet_id : next_id(mqtt);
    }
    if (out_packet_id != NULL) {
        *out_packet_id = id;
    }
    memset(&param, 0, sizeof(param));
    param.message.topic.topic.utf8 = (const uint8_t*)message->topic;
    param.message.topic.topic.size = (uint32_t)message->topic_length;
    param.message.topic.qos = message->qos;
    param.message.payload.data = (uint8_t*)message->payload;
    param.message.payload.len = (uint32_t)message->payload_length;
    param.message_id = id;
    param.dup_flag = message->dup ? 1 : 0;
    param.retain_flag = message->retain ? 1 : 0;
    ret = mqtt_publish(&mqtt->_client, &param);
    if (ret < 0) {
        code = send_failure(mqtt, &op, ret);
    }
    mqtt->_at = NULL;
    return code;
}

static ebisu_mqtt_code_t do_wait(ebisu_zephyr_mqtt_t* mqtt, op_t* op, uint32_t timeout_ms,
        int64_t start)
{
    for (;;) {
        int64_t elapsed = k_uptime_get() - start;
        int64_t wait_ms;
        int keepalive;
        int ready;
        ebisu_mqtt_code_t code;
        if (elapsed >= (int64_t)timeout_ms) {
            return EBISU_MQTT_OK;
        }
        wait_ms = (int64_t)timeout_ms - elapsed;
        keepalive = mqtt_keepalive_time_left(&mqtt->_client);
        if (keepalive == 0) {
            int ret;
            if (mqtt->_client.unacked_ping > 0) {
                ebisu_z_log(mqtt->_logger, EBISU_LOG_ERROR, "the broker didn't answer PINGREQ");
                abort_connection(mqtt);
                return EBISU_MQTT_ERR_PING_TIMEOUT;
            }
            ret = mqtt_live(&mqtt->_client);
            if (ret < 0 && ret != -EAGAIN) {
                return send_failure(mqtt, op, ret);
            }
            continue;
        }
        if (keepalive > 0 && keepalive < wait_ms) {
            wait_ms = keepalive;
        }
        ready = ebisu_z_wait(mqtt->_socket, false, wait_ms);
        if (ready < 0) {
            op->status->sock_error = ebisu_z_io_error(errno);
            op->status->sock_error_detail = errno;
            abort_connection(mqtt);
            return EBISU_MQTT_ERR_RECV;
        }
        if (ready == 0) {
            continue;
        }
        code = input(mqtt, op);
        if (code != EBISU_MQTT_OK || op->packet) {
            return code;
        }
        if (mqtt->_socket < 0) {
            return EBISU_MQTT_ERR_CLOSED;
        }
    }
}

static ebisu_mqtt_code_t mqtt_wait_op(ebisu_mqtt_t* self, uint32_t timeout_ms,
        const ebisu_mqtt_handler_t* handler, ebisu_mqtt_status_t* out_status)
{
    ebisu_zephyr_mqtt_t* mqtt = EBISU_CONTAINER_OF(self, ebisu_zephyr_mqtt_t, base);
    ebisu_mqtt_status_t status;
    ebisu_mqtt_status_t* s = out_status != NULL ? out_status : &status;
    ebisu_mqtt_code_t code;
    int64_t start = k_uptime_get();
    op_t op;
    op_begin(mqtt, &op, handler, s);
    if (!mqtt->_connected) {
        mqtt->_at = NULL;
        return EBISU_MQTT_ERR_FAIL;
    }
    code = do_wait(mqtt, &op, timeout_ms, start);
    s->waited_ms = (uint32_t)(k_uptime_get() - start);
    mqtt->_at = NULL;
    return code;
}

static void mqtt_disconnect_op(ebisu_mqtt_t* self)
{
    ebisu_zephyr_mqtt_t* mqtt = EBISU_CONTAINER_OF(self, ebisu_zephyr_mqtt_t, base);
    if (mqtt->_connected) {
        /* DISCONNECT, and the connection's end. */
        (void)DISCONNECT(&mqtt->_client);
    }
    abort_connection(mqtt);
}

static const ebisu_mqtt_ops_t mqtt_ops = {
    mqtt_connect_op,
    mqtt_subscribe_op,
    mqtt_publish_op,
    mqtt_wait_op,
    mqtt_disconnect_op
};

void ebisu_zephyr_mqtt_init(ebisu_zephyr_mqtt_t* mqtt, const ebisu_zephyr_tls_t* tls,
        uint8_t* rx, size_t rx_size, uint8_t* tx, size_t tx_size, char* message,
        size_t message_size)
{
    memset(mqtt, 0, sizeof(*mqtt));
    mqtt->base.ops = &mqtt_ops;
    mqtt->_tls = tls;
    mqtt->_rx = rx;
    mqtt->_rx_size = rx_size;
    mqtt->_tx = tx;
    mqtt->_tx_size = tx_size;
    mqtt->_message = message;
    mqtt->_message_size = message_size;
    mqtt->_to_recv = 30;
    mqtt->_to_send = 30;
    mqtt->_to_connect = 30;
    mqtt->_socket = -1;
}

void ebisu_zephyr_mqtt_set_timeouts(ebisu_zephyr_mqtt_t* mqtt, unsigned int to_recv,
        unsigned int to_send, unsigned int to_connect)
{
    mqtt->_to_recv = to_recv;
    mqtt->_to_send = to_send;
    mqtt->_to_connect = to_connect;
}

void ebisu_zephyr_mqtt_set_logger(ebisu_zephyr_mqtt_t* mqtt, ebisu_logger_t* logger)
{
    mqtt->_logger = logger;
}

/* vim:set ts=4 sts=4 sw=4 et fenc=UTF-8 ff=unix: */
