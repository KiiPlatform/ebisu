/* kmqtt: MQTT 3.1 and 3.1.1 over an ebisu_socket_t, as an ebisu_mqtt_t. What
 * it does is what kii's push task did on its socket, moved here with the task
 * left driving it. */
#include "kmqtt.h"
#include "kmqtt_impl.h"

#include <string.h>

#include <ebisu_mem.h>
#include <ebisu_object.h>

#ifdef EBISU_NO_LOG
#define _log(mqtt, level, ...) ((void)0)
#else
#define _log(mqtt, level, ...) ebisu_log((mqtt)->_logger, (level), __VA_ARGS__)
#endif

/* What the time since the last packet is taken to grow by, without a
 * monotonic clock: for a packet read, and for one sent. */
#define ARRIVED_MSG_READ_TIME 500
#define MSG_SEND_TIME 500
/* How long recv_wait waits at a time, within the caller's timeout. */
#define RECV_WAIT_TURN_MS 100
/* The longest remaining length four bytes can carry. */
#define REMAINING_LENGTH_MAX ((size_t)268435455UL)

void kmqtt_init(kmqtt_t* mqtt)
{
    memset(mqtt, 0, sizeof(*mqtt));
    mqtt->base.ops = &_kmqtt_ops;
    mqtt->_version = EBISU_MQTT_VERSION_3_1_1;
    mqtt->_clean_session = true;
    mqtt->_pingresp_received = true;
}

void kmqtt_set_socket(kmqtt_t* mqtt, ebisu_socket_t* socket, uint32_t to_recv_sec)
{
    mqtt->_socket = socket;
    mqtt->_to_recv_sec = to_recv_sec;
}

void kmqtt_set_buff(kmqtt_t* mqtt, char* buff, size_t buff_size)
{
    mqtt->_buff = buff;
    mqtt->_buff_size = (buff != NULL) ? buff_size : 0;
}

void kmqtt_set_system(kmqtt_t* mqtt, ebisu_system_t* system)
{
    mqtt->_system = system;
}

void kmqtt_set_logger(kmqtt_t* mqtt, ebisu_logger_t* logger)
{
    mqtt->_logger = logger;
}

/* The clock and the waits. */

static bool _has_clock(const kmqtt_t* mqtt)
{
    return mqtt->_system != NULL && mqtt->_system->ops != NULL &&
        mqtt->_system->ops->monotonic_ms != NULL;
}

static void _delay_ms(kmqtt_t* mqtt, uint32_t ms)
{
    if (mqtt->_system != NULL && mqtt->_system->ops != NULL &&
            mqtt->_system->ops->delay_ms != NULL) {
        mqtt->_system->ops->delay_ms(mqtt->_system, ms);
    }
}

/* Starts the time since the last packet that counts for the keep-alive again,
 * at ms. */
static uint32_t _sat_add(uint32_t a, uint32_t b)
{
    return b > UINT32_MAX - a ? UINT32_MAX : a + b;
}

static void _reset_elapsed(kmqtt_t* mqtt, uint32_t ms)
{
    mqtt->_elapsed_ms = ms;
    mqtt->_waited_ms = _sat_add(mqtt->_waited_ms, ms);
    if (_has_clock(mqtt)) {
        // Unsigned, so this wraps round and back again if the clock is below
        // ms, and the difference taken in _elapsed_ms() is still ms.
        mqtt->_elapsed_since_ms = mqtt->_system->ops->monotonic_ms(mqtt->_system) - ms;
    }
}

/* That time, in milliseconds, at most UINT32_MAX. */
static uint32_t _elapsed_ms(const kmqtt_t* mqtt)
{
    if (!_has_clock(mqtt)) {
        return mqtt->_elapsed_ms;
    }
    uint64_t ms = mqtt->_system->ops->monotonic_ms(mqtt->_system) - mqtt->_elapsed_since_ms;
    return ms > UINT32_MAX ? UINT32_MAX : (uint32_t)ms;
}

/* Adds to it, stopping at UINT32_MAX rather than wrapping round to a time at
 * which no PINGREQ is due. */
static void _add_elapsed_ms(kmqtt_t* mqtt, uint32_t ms)
{
    mqtt->_elapsed_ms = _sat_add(mqtt->_elapsed_ms, ms);
    mqtt->_waited_ms = _sat_add(mqtt->_waited_ms, ms);
}

/* The receive timeout in milliseconds, or UINT32_MAX if it is longer. */
static uint32_t _to_recv_ms(const kmqtt_t* mqtt)
{
    if (mqtt->_to_recv_sec > UINT32_MAX / 1000) {
        return UINT32_MAX;
    }
    return mqtt->_to_recv_sec * 1000;
}

/* The status and the end of a connection. */

static void _status_init(ebisu_mqtt_status_t* status)
{
    status->connack = -1;
    status->session_present = false;
    status->detail = 0;
    status->sock_error = EBISU_SOCK_ERROR_NONE;
    status->sock_error_detail = 0;
    status->waited_ms = 0;
}

/* What the socket says of the operation that just failed, asked before
 * anything else is done with it, closing it included. */
static void _record_sock_error(kmqtt_t* mqtt, ebisu_mqtt_status_t* status)
{
    const ebisu_socket_ops_t* ops = mqtt->_socket->ops;
    status->sock_error_detail = 0;
    status->sock_error = (ops->last_error != NULL) ?
        ops->last_error(mqtt->_socket, &status->sock_error_detail) : EBISU_SOCK_ERROR_NONE;
}

static void _close(kmqtt_t* mqtt)
{
    if (mqtt->_sock_connected) {
        mqtt->_socket->ops->close(mqtt->_socket);
    }
    mqtt->_sock_connected = false;
    mqtt->_mqtt_connected = false;
    mqtt->_unacked_first = 0;
    mqtt->_unacked_last = 0;
}

/* Ends the connection with code, which the socket failing says more of. */
static ebisu_mqtt_code_t _lost(kmqtt_t* mqtt, ebisu_mqtt_code_t code, ebisu_mqtt_status_t* status)
{
    if (code == EBISU_MQTT_ERR_SEND || code == EBISU_MQTT_ERR_RECV) {
        _record_sock_error(mqtt, status);
    }
    _reset_elapsed(mqtt, 0);
    _close(mqtt);
    return code;
}

/* Ends a connection on which the broker sent what MQTT doesn't allow where it
 * came, or what isn't what its type says: MQTT has the client close the
 * connection then, as nothing read after it can be trusted. */
static ebisu_mqtt_code_t _refuse(kmqtt_t* mqtt, ebisu_mqtt_code_t code, uint32_t detail,
        ebisu_mqtt_status_t* status)
{
    status->detail = detail;
    return _lost(mqtt, code, status);
}

/* Encoding and sending. */

int _kmqtt_encode(char* buf, unsigned long remaining_length)
{
    int rc = 0;
    char d;
    do {
        d = remaining_length % 128;
        remaining_length /= 128;
        if (remaining_length > 0) {
            d |= 0x80;
        }
        buf[rc++] = d;
    } while (remaining_length > 0 && rc < 5);
    return rc;
}

int _kmqtt_decode(const char* buf, unsigned long* remaining_length)
{
    int i = 0;
    /* Of the type it adds to: 127 times 128 cubed fits in a 32-bit int, but
       not in a 16-bit one. */
    unsigned long multiplier = 1;
    *remaining_length = 0;
    do {
        if (i > 3) {
            return -1;
        }
        *remaining_length += (buf[i] & 127) * multiplier;
        multiplier *= 128;
    } while ((buf[i++] & 128) != 0);
    // In as few bytes as it takes, so a last byte of 0 is one too many: 0x80
    // 0x00 is 0 written twice as long as it need be.
    if (i > 1 && buf[i - 1] == 0x00) {
        return -1;
    }
    return i;
}

/* Sends all of data, in as many sends as the socket takes. A non-blocking
 * socket's EBISU_SOCK_AGAIN is a failure. */
static ebisu_sock_code_t _send_all(kmqtt_t* mqtt, const char* data, size_t length)
{
    size_t total_sent = 0;
    while (total_sent < length) {
        size_t sent_len = 0;
        ebisu_sock_code_t res = mqtt->_socket->ops->send(mqtt->_socket,
                data + total_sent, length - total_sent, &sent_len);
        if (res != EBISU_SOCK_OK) {
            return EBISU_SOCK_FAIL;
        }
        total_sent += sent_len;
    }
    return EBISU_SOCK_OK;
}

/* Moves a packet built at offset 8 of the buffer, its variable header and
 * payload of length bytes, down behind its fixed header, which byte1 starts,
 * and returns the packet's whole length. */
static size_t _put_fixed_header(kmqtt_t* mqtt, char byte1, size_t length)
{
    char* buff = mqtt->_buff;
    size_t j = 0;
    buff[j++] = byte1;
    j += (size_t)_kmqtt_encode(&buff[j], (unsigned long)length);
    memmove(&buff[j], &buff[8], length);
    return j + length;
}

static void _put_string(char* buff, size_t* i, const char* s, size_t length)
{
    buff[(*i)++] = (char)((length & 0xff00) >> 8);
    buff[(*i)++] = (char)(length & 0x00ff);
    if (length > 0) {
        memcpy(&buff[*i], s, length);
    }
    *i += length;
}

/* A packet on its way out through the buffer: what is put in it is sent
 * whenever it is full, and what is left when flushed, so that a packet that
 * fits takes one send, and one that doesn't needn't fit. */
typedef struct {
    kmqtt_t* mqtt;
    size_t used;
    ebisu_sock_code_t res;
} out_t;

static void _out_flush(out_t* out)
{
    if (out->res == EBISU_SOCK_OK && out->used > 0) {
        out->res = _send_all(out->mqtt, out->mqtt->_buff, out->used);
    }
    out->used = 0;
}

static void _out_put(out_t* out, const char* data, size_t length)
{
    kmqtt_t* mqtt = out->mqtt;
    while (length > 0 && out->res == EBISU_SOCK_OK) {
        if (out->used == mqtt->_buff_size) {
            _out_flush(out);
        }
        size_t n = mqtt->_buff_size - out->used;
        if (n > length) {
            n = length;
        }
        memcpy(mqtt->_buff + out->used, data, n);
        out->used += n;
        data += n;
        length -= n;
    }
}

/* Sends a packet that is a fixed header alone: PINGREQ or DISCONNECT. */
static ebisu_sock_code_t _send_header_only(kmqtt_t* mqtt, char byte1)
{
    char buff[2];
    buff[0] = byte1;
    buff[1] = 0x00;
    return _send_all(mqtt, buff, sizeof(buff));
}

/* Sends PUBACK, which acknowledges the message with packet identifier id. */
static ebisu_sock_code_t _send_puback(kmqtt_t* mqtt, uint16_t id)
{
    char buff[4];
    buff[0] = (char)0x40;
    buff[1] = 0x02;
    buff[2] = (char)(id >> 8);
    buff[3] = (char)(id & 0xff);
    return _send_all(mqtt, buff, sizeof(buff));
}

/* Receiving. */

/* Reads the first byte of a fixed header. EBISU_SOCK_OK with *out_received 0
 * is the end of the stream: the broker closed the connection. */
static ebisu_sock_code_t _recv_byte1(kmqtt_t* mqtt, char* out_byte1, size_t* out_received)
{
    char c = '\0';
    *out_received = 0;
    ebisu_sock_code_t res = mqtt->_socket->ops->recv(mqtt->_socket, &c, 1, out_received);
    *out_byte1 = c;
    return res;
}

/* Reads the rest of a fixed header, the remaining length. */
static ebisu_sock_code_t _recv_remaining_length(kmqtt_t* mqtt, unsigned long* out_length)
{
    size_t received = 0;
    char buff[4];
    for (int i = 0; i < 4; ++i) {
        char c = '\0';
        ebisu_sock_code_t res = mqtt->_socket->ops->recv(mqtt->_socket, &c, 1, &received);
        if (res != EBISU_SOCK_OK || received == 0) {
            // A failure, a non-blocking socket's EBISU_SOCK_AGAIN, or the end
            // of the stream.
            return EBISU_SOCK_FAIL;
        }
        buff[i] = c;
        if ((c & 128) == 0) {
            break;
        }
    }
    // MQTT allows four bytes. A fourth that says more follow leaves the stream
    // at a byte that is no packet's start.
    if (_kmqtt_decode(buff, out_length) < 0) {
        return EBISU_SOCK_FAIL;
    }
    return EBISU_SOCK_OK;
}

/* Reads a fixed header whole: its first byte, and its remaining length. */
static ebisu_sock_code_t _recv_fixed_header(kmqtt_t* mqtt, char* out_byte1, unsigned long* out_length)
{
    size_t received = 0;
    ebisu_sock_code_t res = _recv_byte1(mqtt, out_byte1, &received);
    if (res != EBISU_SOCK_OK || received == 0) {
        return EBISU_SOCK_FAIL;
    }
    return _recv_remaining_length(mqtt, out_length);
}

/* Reads exactly length bytes into buff. Nothing to read is read: a PUBLISH
 * with nothing after its fixed header is then refused as malformed, rather
 * than taken for a failed receive. */
static ebisu_sock_code_t _recv_exact(kmqtt_t* mqtt, unsigned long length, char* buff)
{
    size_t received = 0;
    size_t total = 0;
    while (total < length) {
        ebisu_sock_code_t res = mqtt->_socket->ops->recv(mqtt->_socket,
                buff + total, length - total, &received);
        if (res != EBISU_SOCK_OK || received == 0) {
            return EBISU_SOCK_FAIL;
        }
        total += received;
    }
    return EBISU_SOCK_OK;
}

/* Reads and drops length bytes, asking for no more than is left of the
 * packet: recv on a stream socket returns whatever is there up to the size
 * asked for, so asking for more takes the start of the next packet too. */
static ebisu_sock_code_t _recv_trash(kmqtt_t* mqtt, unsigned long length)
{
    enum { buff_size = 256 };
    char buff[buff_size];
    size_t received = 0;
    size_t total = 0;
    while (total < length) {
        size_t to_read = length - total;
        if (to_read > buff_size) {
            to_read = buff_size;
        }
        ebisu_sock_code_t res = mqtt->_socket->ops->recv(mqtt->_socket, buff, to_read, &received);
        if (res != EBISU_SOCK_OK || received == 0) {
            return EBISU_SOCK_FAIL;
        }
        total += received;
    }
    return EBISU_SOCK_OK;
}

/* Whether recv returning EBISU_SOCK_FAIL just now means the connection is
 * lost, rather than that the receive timeout ran out: only the socket's
 * recv_timed_out can tell. Without one, take it for a timeout, as on an idle
 * connection the receive keeps timing out. */
static bool _recv_lost(kmqtt_t* mqtt)
{
    ebisu_socket_t* sock = mqtt->_socket;
    if (sock->ops->recv_timed_out == NULL) {
        return false;
    }
    return !sock->ops->recv_timed_out(sock);
}


/* Packet identifiers. */

/* Whether id is one of those given from first to last, which go from 2 to
 * 65535 and then from 2 again: 1 is SUBSCRIBE's. */
static bool _is_id_given(uint16_t first, uint16_t last, uint16_t id)
{
    if (id < 2 || first == 0) {
        return false;
    }
    return first <= last ? (first <= id && id <= last) : (id >= first || id <= last);
}

/* The next packet identifier for a message at QoS 1. */
static uint16_t _next_id(kmqtt_t* mqtt)
{
    const uint16_t last = mqtt->_last_id;
    mqtt->_last_id = (last < 2 || last == 65535) ? 2 : (uint16_t)(last + 1);
    return mqtt->_last_id;
}

/* A message the broker sends: its fixed header read, the rest of it here. */
static ebisu_mqtt_code_t _recv_publish(kmqtt_t* mqtt, char byte1, unsigned long length,
        const ebisu_mqtt_handler_t* handler, ebisu_mqtt_status_t* status)
{
    const unsigned int qos = ((unsigned char)byte1 >> 1) & 0x03;
    const bool dup = ((unsigned char)byte1 & 0x08) != 0;
    const bool retain = ((unsigned char)byte1 & 0x01) != 0;
    if (qos > 1 || (qos == 0 && dup)) {
        // QoS 2, or 3, which there is none of, or DUP at QoS 0, which no
        // message sent again has (section 3.3.1.1): the broker has broken the
        // protocol.
        return _refuse(mqtt, EBISU_MQTT_ERR_PROTOCOL, (unsigned char)byte1, status);
    }
    const unsigned long id_size = (qos == 1) ? 2 : 0;
    bool has_id = false;
    uint16_t id = 0;
    if (length > mqtt->_buff_size) {
        // Dropped. Its topic's length is read on the way, to tell one with no
        // topic, or no room for its topic and packet identifier, as malformed.
        // Of one at QoS 1, the packet identifier is read too, for it to be
        // acknowledged all the same: the broker would send it again and
        // again, and it would never fit. The topic itself goes unchecked.
        bool malformed = true;
        unsigned long left = length;
        if (left >= 2) {
            char two[2];
            if (_recv_exact(mqtt, 2, two) != EBISU_SOCK_OK) {
                return _lost(mqtt, EBISU_MQTT_ERR_RECV, status);
            }
            left -= 2;
            unsigned long topic_size = (unsigned char)two[0] * 256 + (unsigned char)two[1];
            if (topic_size != 0 && topic_size + id_size <= left) {
                if (_recv_trash(mqtt, topic_size) != EBISU_SOCK_OK) {
                    return _lost(mqtt, EBISU_MQTT_ERR_RECV, status);
                }
                left -= topic_size;
                malformed = false;
                if (id_size > 0) {
                    if (_recv_exact(mqtt, 2, two) != EBISU_SOCK_OK) {
                        return _lost(mqtt, EBISU_MQTT_ERR_RECV, status);
                    }
                    left -= 2;
                    id = (uint16_t)((unsigned char)two[0] * 256 + (unsigned char)two[1]);
                    has_id = true;
                    malformed = (id == 0);
                }
                if (!malformed && _recv_trash(mqtt, left) != EBISU_SOCK_OK) {
                    return _lost(mqtt, EBISU_MQTT_ERR_RECV, status);
                }
            }
        }
        if (malformed) {
            return _refuse(mqtt, EBISU_MQTT_ERR_MALFORMED, (uint32_t)length, status);
        }
        _add_elapsed_ms(mqtt, ARRIVED_MSG_READ_TIME);
        if (handler->on_dropped != NULL) {
            handler->on_dropped((size_t)length, handler->userdata);
        }
    } else {
        char* buff = mqtt->_buff;
        memset(buff, '\0', mqtt->_buff_size);
        if (_recv_exact(mqtt, length, buff) != EBISU_SOCK_OK) {
            return _lost(mqtt, EBISU_MQTT_ERR_RECV, status);
        }
        _add_elapsed_ms(mqtt, ARRIVED_MSG_READ_TIME);
        // The topic's length, the topic, at QoS 1 a packet identifier, and
        // the payload. The length comes from the broker: read its bytes
        // unsigned, as char may be signed, and check the topic and the packet
        // identifier fit before taking the rest for the payload.
        bool malformed = true;
        unsigned long topic_size = 0;
        if (length >= 2) {
            topic_size = (unsigned char)buff[0] * 256 + (unsigned char)buff[1];
            if (topic_size + id_size <= length - 2) {
                const char* id_ptr = buff + 2 + topic_size;
                if (id_size > 0) {
                    has_id = true;
                    id = (uint16_t)((unsigned char)id_ptr[0] * 256 + (unsigned char)id_ptr[1]);
                }
                malformed = !ebisu_mqtt_is_topic_name(buff + 2, topic_size) || (has_id && id == 0);
            }
        }
        if (malformed) {
            return _refuse(mqtt, EBISU_MQTT_ERR_MALFORMED, (uint32_t)length, status);
        }
        ebisu_mqtt_message_t message;
        message.payload = buff + 2 + topic_size + id_size;
        message.payload_length = length - topic_size - 2 - id_size;
        // Moved back over its length, the topic is terminated two bytes short
        // of where it ended, so the packet identifier and the payload stay
        // where they are.
        memmove(buff, buff + 2, topic_size);
        buff[topic_size] = '\0';
        message.topic = buff;
        message.topic_length = topic_size;
        message.qos = (uint8_t)qos;
        message.retain = retain;
        message.dup = dup;
        message.packet_id = id;
        handler->on_message(&message, handler->userdata);
    }
    // Once the handler has had it, so that a message lost on its way to the
    // application is sent again.
    if (has_id && _send_puback(mqtt, id) != EBISU_SOCK_OK) {
        return _lost(mqtt, EBISU_MQTT_ERR_SEND, status);
    }
    return EBISU_MQTT_OK;
}

/* The operations. */

static bool _socket_usable(const kmqtt_t* mqtt)
{
    const ebisu_socket_t* sock = mqtt->_socket;
    return sock != NULL && sock->ops != NULL && sock->ops->connect != NULL &&
        sock->ops->send != NULL && sock->ops->recv != NULL && sock->ops->close != NULL;
}

/* The most bytes a string in a packet has, as its two length bytes say. */
#define STRING_MAX 65535

/* Whether CONNECT can carry the will: a message on a topic name, at QoS 0 or
 * 1, with a topic and a payload each of strings' length at most. */
static bool _will_carried(const ebisu_mqtt_message_t* will)
{
    return will->topic != NULL && will->topic_length <= STRING_MAX &&
        ebisu_mqtt_is_topic_name(will->topic, will->topic_length) &&
        (will->payload != NULL || will->payload_length == 0) &&
        will->payload_length <= STRING_MAX && will->qos <= 1;
}

static ebisu_mqtt_code_t _connect(ebisu_mqtt_t* self, const ebisu_mqtt_connect_t* c,
        ebisu_mqtt_status_t* out_status)
{
    kmqtt_t* mqtt = EBISU_CONTAINER_OF(self, kmqtt_t, base);
    ebisu_mqtt_status_t local;
    ebisu_mqtt_status_t* status = out_status != NULL ? out_status : &local;
    _status_init(status);
    if (mqtt->_sock_connected || !_socket_usable(mqtt) || c == NULL || c->host == NULL ||
            c->client_id == NULL ||
            (c->version != EBISU_MQTT_VERSION_3_1 && c->version != EBISU_MQTT_VERSION_3_1_1)) {
        return EBISU_MQTT_ERR_FAIL;
    }
    // kmqtt sends PINGREQ between receives, and on an idle connection a
    // receive lasts its timeout. Without one, it lasts until the broker,
    // having heard nothing for one and a half keep-alives, closes the
    // connection; with one as long as the keep-alive or longer, PINGREQ comes
    // too late. A timeout above 0 and below the keep-alive lets kmqtt send it
    // in time.
    if (c->keep_alive_sec > 0 && (mqtt->_to_recv_sec == 0 ||
                mqtt->_to_recv_sec >= c->keep_alive_sec)) {
        return EBISU_MQTT_ERR_FAIL;
    }
    const ebisu_mqtt_message_t* will = c->will;
    const char* protocol_name = c->version == EBISU_MQTT_VERSION_3_1 ? "MQIsdp" : "MQTT";
    const size_t protocol_name_len = strlen(protocol_name);
    const size_t client_id_len = strlen(c->client_id);
    const size_t username_len = c->username != NULL ? strlen(c->username) : 0;
    const size_t password_len = c->password != NULL ? strlen(c->password) : 0;
    if (client_id_len > STRING_MAX || username_len > STRING_MAX || password_len > STRING_MAX ||
            (will != NULL && !_will_carried(will))) {
        return EBISU_MQTT_ERR_FAIL;
    }
    const size_t will_size = will == NULL ? 0 : 4 + will->topic_length + will->payload_length;
    // The 8 bytes kept for the fixed header, the variable header with the
    // protocol name, 2 bytes before each string, and a terminator after the
    // last, as kii's task counted it.
    if (mqtt->_buff == NULL || mqtt->_buff_size < 21 + protocol_name_len + client_id_len +
            will_size + username_len + password_len) {
        return EBISU_MQTT_ERR_TOO_LARGE_DATA;
    }

    ebisu_sock_code_t con_res = mqtt->_socket->ops->connect(mqtt->_socket, c->host, c->port);
    if (con_res != EBISU_SOCK_OK) {
        _record_sock_error(mqtt, status);
        return EBISU_MQTT_ERR_CONNECT;
    }
    mqtt->_sock_connected = true;
    mqtt->_version = c->version;
    mqtt->_clean_session = c->clean_session;
    mqtt->_keep_alive_sec = c->keep_alive_sec;

    char* buff = mqtt->_buff;
    memset(buff, 0, mqtt->_buff_size);
    size_t i = 8;
    _put_string(buff, &i, protocol_name, protocol_name_len);
    buff[i++] = (char)(c->version == EBISU_MQTT_VERSION_3_1 ? 0x03 : 0x04);
    /* User Name, Password, Will Retain, Will QoS, Will Flag, Clean Session. */
    unsigned char flags = c->clean_session ? 0x02 : 0x00;
    if (c->username != NULL) {
        flags |= 0x80;
    }
    if (c->password != NULL) {
        flags |= 0x40;
    }
    if (will != NULL) {
        flags |= 0x04 | (will->qos == 1 ? 0x08 : 0x00) | (will->retain ? 0x20 : 0x00);
    }
    buff[i++] = (char)flags;
    buff[i++] = (char)((c->keep_alive_sec & 0xff00) >> 8);
    buff[i++] = (char)(c->keep_alive_sec & 0x00ff);
    _put_string(buff, &i, c->client_id, client_id_len);
    if (will != NULL) {
        _put_string(buff, &i, will->topic, will->topic_length);
        _put_string(buff, &i, will->payload, will->payload_length);
    }
    if (c->username != NULL) {
        _put_string(buff, &i, c->username, username_len);
    }
    if (c->password != NULL) {
        _put_string(buff, &i, c->password, password_len);
    }
    const size_t packet_len = _put_fixed_header(mqtt, 0x10, i - 8);
    ebisu_sock_code_t send_res = _send_all(mqtt, buff, packet_len);
    // The packet, where it was built and where it was sent from, carries the
    // password.
    ebisu_secure_zero(buff, i);
    if (send_res != EBISU_SOCK_OK) {
        return _lost(mqtt, EBISU_MQTT_ERR_SEND, status);
    }
    _log(mqtt, EBISU_LOG_DEBUG, "> CONNECT to %s:%u", c->host, (unsigned)c->port);
    // The keep-alive counts from CONNECT.
    _reset_elapsed(mqtt, 0);

    char byte1 = 0;
    unsigned long length = 0;
    if (_recv_fixed_header(mqtt, &byte1, &length) != EBISU_SOCK_OK) {
        return _lost(mqtt, EBISU_MQTT_ERR_RECV, status);
    }
    // CONNACK has to be the first packet, with no flags, and its variable
    // header is always 2 bytes: after one that says otherwise, what is read
    // next wouldn't be where the next packet starts.
    if ((unsigned char)byte1 != 0x20 || length != 2) {
        return _refuse(mqtt, EBISU_MQTT_ERR_PROTOCOL, (unsigned char)byte1, status);
    }
    char ack[2];
    if (_recv_exact(mqtt, 2, ack) != EBISU_SOCK_OK) {
        return _lost(mqtt, EBISU_MQTT_ERR_RECV, status);
    }
    const unsigned char return_code = (unsigned char)ack[1];
    // MQTT 3.1.1's acknowledge flags are Session Present alone, which only a
    // connection accepted for a session the broker was asked to keep may have
    // (section 3.2.2). MQTT 3.1 has a byte there that it doesn't use.
    const unsigned char ack_flags = (unsigned char)ack[0];
    if (c->version != EBISU_MQTT_VERSION_3_1 && ((ack_flags & 0xfe) != 0 ||
            ((ack_flags & 0x01) != 0 && (return_code != 0 || c->clean_session)))) {
        return _refuse(mqtt, EBISU_MQTT_ERR_PROTOCOL, 0x20, status);
    }
    status->connack = return_code;
    status->session_present = c->version != EBISU_MQTT_VERSION_3_1 && (ack_flags & 0x01) != 0;
    _log(mqtt, EBISU_LOG_DEBUG, "< CONNACK %u", (unsigned)return_code);
    if (return_code != 0) {
        _reset_elapsed(mqtt, 0);
        _close(mqtt);
        return EBISU_MQTT_ERR_REFUSED;
    }
    // The last connection's PINGREQ no longer counts, nor its messages
    // awaiting PUBACK.
    mqtt->_pingresp_received = true;
    mqtt->_pingresp_sought = false;
    mqtt->_mqtt_connected = true;
    mqtt->_unacked_first = 0;
    mqtt->_unacked_last = 0;
    return EBISU_MQTT_OK;
}

static ebisu_mqtt_code_t _subscribe(ebisu_mqtt_t* self,
        const ebisu_mqtt_subscription_t* subscriptions, size_t count,
        const ebisu_mqtt_handler_t* handler, uint8_t* out_granted,
        ebisu_mqtt_status_t* out_status)
{
    kmqtt_t* mqtt = EBISU_CONTAINER_OF(self, kmqtt_t, base);
    ebisu_mqtt_status_t local;
    ebisu_mqtt_status_t* status = out_status != NULL ? out_status : &local;
    _status_init(status);
    if (!mqtt->_mqtt_connected || subscriptions == NULL || count == 0 || out_granted == NULL ||
            handler == NULL || handler->on_message == NULL || handler->on_puback == NULL) {
        return EBISU_MQTT_ERR_FAIL;
    }
    // The 8 bytes kept for the fixed header, the packet identifier, and for
    // each filter 2 bytes before it and its QoS after it, one byte more than
    // it takes for a terminator, as kii's task counted it.
    size_t size = 10;
    for (size_t k = 0; k < count; ++k) {
        if (subscriptions[k].topic == NULL || subscriptions[k].qos > 1) {
            return EBISU_MQTT_ERR_FAIL;
        }
        const size_t len = strlen(subscriptions[k].topic);
        if (len > STRING_MAX) {
            return EBISU_MQTT_ERR_FAIL;
        }
        size += 3 + len;
    }
    if (mqtt->_buff_size < size || count > REMAINING_LENGTH_MAX / 3) {
        return EBISU_MQTT_ERR_TOO_LARGE_DATA;
    }
    char* buff = mqtt->_buff;
    memset(buff, 0, mqtt->_buff_size);
    size_t i = 8;
    // The packet identifier: 1, free again once its SUBACK has come, which
    // this waits for. Messages at QoS 1 take 2 and on.
    buff[i++] = 0x00;
    buff[i++] = 0x01;
    for (size_t k = 0; k < count; ++k) {
        _put_string(buff, &i, subscriptions[k].topic, strlen(subscriptions[k].topic));
        buff[i++] = (char)subscriptions[k].qos;
    }
    const size_t packet_len = _put_fixed_header(mqtt, (char)0x82, i - 8);
    if (_send_all(mqtt, buff, packet_len) != EBISU_SOCK_OK) {
        return _lost(mqtt, EBISU_MQTT_ERR_SEND, status);
    }
    _log(mqtt, EBISU_LOG_DEBUG, "> SUBSCRIBE of %lu topic filters", (unsigned long)count);

    for (;;) {
        char byte1 = 0;
        unsigned long length = 0;
        if (_recv_fixed_header(mqtt, &byte1, &length) != EBISU_SOCK_OK) {
            return _lost(mqtt, EBISU_MQTT_ERR_RECV, status);
        }
        if (((unsigned char)byte1 & 0xf0) == 0x30) {
            // A broker may send messages before SUBACK, as one that kept the
            // session does, for the subscription it kept.
            ebisu_mqtt_code_t res = _recv_publish(mqtt, byte1, length, handler, status);
            if (res != EBISU_MQTT_OK) {
                return res;
            }
            continue;
        }
        // With no flags, the packet identifier, and a return code for each
        // filter.
        if ((unsigned char)byte1 != 0x90 || length != 2 + count) {
            return _refuse(mqtt, EBISU_MQTT_ERR_PROTOCOL, (unsigned char)byte1, status);
        }
        // The packet identifier and the return codes, read together into the
        // buffer, which SUBSCRIBE took more of.
        if (_recv_exact(mqtt, (unsigned long)(2 + count), buff) != EBISU_SOCK_OK) {
            return _lost(mqtt, EBISU_MQTT_ERR_RECV, status);
        }
        memcpy(out_granted, buff + 2, count);
        bool expected = buff[0] == 0x00 && buff[1] == 0x01;
        // Each the QoS asked for or lower, which the broker may grant, or
        // 0x80: neither a higher one nor a reserved code.
        for (size_t k = 0; k < count && expected; ++k) {
            expected = out_granted[k] == 0x80 || out_granted[k] <= subscriptions[k].qos;
        }
        if (!expected) {
            return _refuse(mqtt, EBISU_MQTT_ERR_PROTOCOL, (unsigned char)byte1, status);
        }
        _log(mqtt, EBISU_LOG_DEBUG, "< SUBACK");
        return EBISU_MQTT_OK;
    }
}

static ebisu_mqtt_code_t _publish(ebisu_mqtt_t* self, const ebisu_mqtt_message_t* message,
        uint16_t* out_packet_id, ebisu_mqtt_status_t* out_status)
{
    kmqtt_t* mqtt = EBISU_CONTAINER_OF(self, kmqtt_t, base);
    ebisu_mqtt_status_t local;
    ebisu_mqtt_status_t* status = out_status != NULL ? out_status : &local;
    _status_init(status);
    if (out_packet_id != NULL) {
        *out_packet_id = 0;
    }
    if (!mqtt->_mqtt_connected || message == NULL || message->qos > 1 ||
            message->topic == NULL || message->topic_length > STRING_MAX ||
            (message->payload == NULL && message->payload_length > 0) ||
            !ebisu_mqtt_is_topic_name(message->topic, message->topic_length) ||
            mqtt->_buff == NULL || mqtt->_buff_size == 0) {
        return EBISU_MQTT_ERR_FAIL;
    }
    const size_t id_size = message->qos == 1 ? 2 : 0;
    if (message->payload_length > REMAINING_LENGTH_MAX - 2 - message->topic_length - id_size) {
        return EBISU_MQTT_ERR_TOO_LARGE_DATA;
    }
    uint16_t packet_id = 0;
    if (message->qos == 1) {
        packet_id = message->packet_id != 0 ? message->packet_id : _next_id(mqtt);
    }
    char head[7];
    size_t i = 0;
    head[i++] = (char)(0x30 | (message->dup ? 0x08 : 0x00) |
            (message->qos == 1 ? 0x02 : 0x00) | (message->retain ? 0x01 : 0x00));
    i += (size_t)_kmqtt_encode(&head[i],
            (unsigned long)(2 + message->topic_length + id_size + message->payload_length));
    head[i++] = (char)(message->topic_length >> 8);
    head[i++] = (char)(message->topic_length & 0xff);
    char id[2];
    id[0] = (char)(packet_id >> 8);
    id[1] = (char)(packet_id & 0xff);

    out_t out;
    out.mqtt = mqtt;
    out.used = 0;
    out.res = EBISU_SOCK_OK;
    _out_put(&out, head, i);
    _out_put(&out, message->topic, message->topic_length);
    _out_put(&out, id, id_size);
    _out_put(&out, message->payload, message->payload_length);
    _out_flush(&out);
    // Given whether or not the send succeeded: once it failed, part of the
    // message may have reached the broker, and sent again, with DUP, it is to
    // carry the same identifier.
    if (out_packet_id != NULL) {
        *out_packet_id = packet_id;
    }
    if (out.res != EBISU_SOCK_OK) {
        return _lost(mqtt, EBISU_MQTT_ERR_SEND, status);
    }
    _add_elapsed_ms(mqtt, MSG_SEND_TIME);
    if (packet_id != 0) {
        // Its PUBACK may come from now on, and of those before it on this
        // connection still.
        if (mqtt->_unacked_first == 0) {
            mqtt->_unacked_first = packet_id;
        }
        mqtt->_unacked_last = packet_id;
    }
    _log(mqtt, EBISU_LOG_DEBUG, "> PUBLISH at QoS %u, %u", (unsigned)message->qos, (unsigned)packet_id);
    return EBISU_MQTT_OK;
}

/* With the next PINGREQ due and the last one's PINGRESP not read, whether to
 * receive before taking the connection for lost: the PINGRESP may have come
 * behind the packets read since. A socket that can wait tells whether
 * something has come; without one, kmqtt receives once more. */
static bool _pingresp_may_be_there(kmqtt_t* mqtt)
{
    if (mqtt->_pingresp_received) {
        return false;
    }
    ebisu_socket_t* sock = mqtt->_socket;
    if (sock->ops->recv_wait != NULL) {
        return sock->ops->recv_wait(sock, 0);
    }
    if (mqtt->_pingresp_sought) {
        return false;
    }
    mqtt->_pingresp_sought = true;
    return true;
}

static ebisu_mqtt_code_t _wait_once(kmqtt_t* mqtt, uint32_t timeout_ms,
        const ebisu_mqtt_handler_t* handler, ebisu_mqtt_status_t* status)
{
    if (!mqtt->_mqtt_connected || handler == NULL || handler->on_message == NULL ||
            handler->on_puback == NULL) {
        return EBISU_MQTT_ERR_FAIL;
    }
    // A keep-alive of 0 disables PINGREQ. Otherwise send one early enough
    // that a receive running into its timeout still ends within the
    // keep-alive, or, with a receive timeout that leaves no such margin, once
    // the keep-alive is over, which is after any receive that times out,
    // rather than at once: that would come back here straight after sending
    // it, before its PINGRESP could be read. With a socket that can wait,
    // kmqtt receives only once a packet has started to arrive, and stops
    // waiting when PINGREQ is due: it sends it at the keep-alive, as long as
    // the receive timeout is no longer than half of it, the grace a broker
    // gives a client, which a receive of a packet that has started to arrive
    // may still last.
    ebisu_socket_t* sock = mqtt->_socket;
    const uint32_t keep_alive = mqtt->_keep_alive_sec;
    const uint32_t to_recv = mqtt->_to_recv_sec;
    const bool at_keep_alive = sock->ops->recv_wait != NULL && to_recv <= keep_alive / 2;
    // The keep-alive is a uint16_t, so this is at most 65535000 and fits.
    const uint32_t thresh_ms =
        (at_keep_alive || to_recv >= keep_alive ? keep_alive : keep_alive - to_recv) * 1000;
    const uint32_t elapsed_ms = _elapsed_ms(mqtt);
    const bool due = keep_alive > 0 &&
        (at_keep_alive ? elapsed_ms >= thresh_ms : elapsed_ms > thresh_ms);
    if (due && !_pingresp_may_be_there(mqtt)) {
        // The last PINGREQ was never answered, so the connection is gone even
        // though sending may still appear to succeed.
        if (!mqtt->_pingresp_received) {
            status->detail = keep_alive;
            return _lost(mqtt, EBISU_MQTT_ERR_PING_TIMEOUT, status);
        }
        if (_send_header_only(mqtt, (char)0xc0) != EBISU_SOCK_OK) {
            return _lost(mqtt, EBISU_MQTT_ERR_SEND, status);
        }
        _log(mqtt, EBISU_LOG_DEBUG, "> PINGREQ");
        mqtt->_pingresp_received = false;
        mqtt->_pingresp_sought = false;
        _reset_elapsed(mqtt, MSG_SEND_TIME);
        return EBISU_MQTT_OK;
    }
    if (sock->ops->recv_wait != NULL) {
        // Waits for a packet to start arriving, a turn at a time, until
        // timeout_ms runs out, or the receive timeout, should it come first,
        // as a receive would wait, or until PINGREQ is due, which the next
        // wait sends. Once it is due, with something come, which may be the
        // last one's PINGRESP, the wait takes it.
        const uint32_t to_recv_ms = _to_recv_ms(mqtt);
        uint32_t limit = (to_recv_ms > 0 && to_recv_ms < timeout_ms) ? to_recv_ms : timeout_ms;
        if (keep_alive > 0 && at_keep_alive && !due && thresh_ms - elapsed_ms < limit) {
            limit = thresh_ms - elapsed_ms;
        }
        uint32_t waited_ms = 0;
        bool arriving = false;
        while (!arriving && waited_ms < limit) {
            uint32_t turn_ms = RECV_WAIT_TURN_MS < limit - waited_ms ? RECV_WAIT_TURN_MS : limit - waited_ms;
            arriving = sock->ops->recv_wait(sock, turn_ms);
            if (!arriving) {
                waited_ms += turn_ms;
            }
        }
        if (!arriving) {
            _add_elapsed_ms(mqtt, waited_ms);
            return EBISU_MQTT_OK;
        }
    }
    char byte1 = 0;
    size_t received = 0;
    ebisu_sock_code_t res = _recv_byte1(mqtt, &byte1, &received);
    if (res == EBISU_SOCK_OK && received == 0) {
        // End of stream: the broker closed the connection.
        return _lost(mqtt, EBISU_MQTT_ERR_CLOSED, status);
    }
    if (res != EBISU_SOCK_OK) {
        if (res == EBISU_SOCK_FAIL && _recv_lost(mqtt)) {
            return _lost(mqtt, EBISU_MQTT_ERR_RECV, status);
        }
        // No packet has started to arrive: the receive timed out, or
        // returned EBISU_SOCK_AGAIN, as in non-blocking mode.
        _add_elapsed_ms(mqtt, _to_recv_ms(mqtt));
        if (sock->ops->recv_wait == NULL) {
            // So that a socket that returns at once isn't asked over and
            // over, but no longer than the caller asked to wait, which may be
            // to send something soon.
            const uint32_t again_ms = timeout_ms < KMQTT_RECV_AGAIN_WAIT_MS ?
                timeout_ms : KMQTT_RECV_AGAIN_WAIT_MS;
            _add_elapsed_ms(mqtt, again_ms);
            _delay_ms(mqtt, again_ms);
        }
        return EBISU_MQTT_OK;
    }
    unsigned long length = 0;
    if (_recv_remaining_length(mqtt, &length) != EBISU_SOCK_OK) {
        // A packet has started to arrive, so the next read would begin inside
        // it and take its bytes for a fixed header.
        return _lost(mqtt, EBISU_MQTT_ERR_RECV, status);
    }
    const unsigned char b = (unsigned char)byte1;
    if ((b & 0xf0) == 0x30) {
        // The worst case.
        _add_elapsed_ms(mqtt, _to_recv_ms(mqtt));
        return _recv_publish(mqtt, byte1, length, handler, status);
    }
    if (b == 0xd0 && length == 0) {
        _log(mqtt, EBISU_LOG_DEBUG, "< PINGRESP");
        mqtt->_pingresp_received = true;
        _add_elapsed_ms(mqtt, ARRIVED_MSG_READ_TIME);
        return EBISU_MQTT_OK;
    }
    if (b == 0x40 && length == 2 && mqtt->_unacked_first != 0) {
        char id[2];
        if (_recv_exact(mqtt, 2, id) != EBISU_SOCK_OK) {
            return _lost(mqtt, EBISU_MQTT_ERR_RECV, status);
        }
        const uint16_t packet_id = (uint16_t)((unsigned char)id[0] * 256 + (unsigned char)id[1]);
        if (!_is_id_given(mqtt->_unacked_first, mqtt->_unacked_last, packet_id)) {
            // Of no message sent at QoS 1 on this connection.
            return _refuse(mqtt, EBISU_MQTT_ERR_PROTOCOL, b, status);
        }
        _log(mqtt, EBISU_LOG_DEBUG, "< PUBACK %u", (unsigned)packet_id);
        _add_elapsed_ms(mqtt, ARRIVED_MSG_READ_TIME);
        handler->on_puback(packet_id, handler->userdata);
        return EBISU_MQTT_OK;
    }
    // Nothing else comes, once CONNACK and SUBACK have: another CONNACK or
    // SUBACK, an acknowledgement of nothing sent, a packet only a client
    // sends, or one of a reserved type. Nor a PINGRESP or a PUBACK with
    // flags, or of another length, which would otherwise be read as the next
    // packet.
    return _refuse(mqtt, EBISU_MQTT_ERR_PROTOCOL, b, status);
}

static ebisu_mqtt_code_t _wait(ebisu_mqtt_t* self, uint32_t timeout_ms,
        const ebisu_mqtt_handler_t* handler, ebisu_mqtt_status_t* out_status)
{
    kmqtt_t* mqtt = EBISU_CONTAINER_OF(self, kmqtt_t, base);
    ebisu_mqtt_status_t local;
    ebisu_mqtt_status_t* status = out_status != NULL ? out_status : &local;
    _status_init(status);
    // How long it waits, by the clock if there is one, or else by what it
    // adds to the time since the last packet.
    const bool clock = _has_clock(mqtt);
    const uint64_t start_ms = clock ? mqtt->_system->ops->monotonic_ms(mqtt->_system) : 0;
    mqtt->_waited_ms = 0;
    ebisu_mqtt_code_t res = _wait_once(mqtt, timeout_ms, handler, status);
    if (clock) {
        const uint64_t ms = mqtt->_system->ops->monotonic_ms(mqtt->_system) - start_ms;
        status->waited_ms = ms > UINT32_MAX ? UINT32_MAX : (uint32_t)ms;
    } else {
        status->waited_ms = mqtt->_waited_ms;
    }
    return res;
}

static void _disconnect(ebisu_mqtt_t* self)
{
    kmqtt_t* mqtt = EBISU_CONTAINER_OF(self, kmqtt_t, base);
    // On a connection the broker accepted, DISCONNECT tells it the client is
    // leaving rather than lost: it can end the session at once, rather than
    // once the keep-alive runs out. Whether it is sent makes no difference.
    if (mqtt->_mqtt_connected) {
        (void)_send_header_only(mqtt, (char)0xe0);
        _log(mqtt, EBISU_LOG_DEBUG, "> DISCONNECT");
    }
    _close(mqtt);
}

const ebisu_mqtt_ops_t _kmqtt_ops = { _connect, _subscribe, _publish, _wait, _disconnect };

/* vim:set ts=4 sts=4 sw=4 et fenc=UTF-8 ff=unix: */
