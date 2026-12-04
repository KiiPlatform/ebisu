/**
 * @file kii.h
 * @brief Provides REST API access.
 */
#ifndef KII_H
#define KII_H

#include <ebisu_http.h>
#include <ebisu_http_date.h>
#include <ebisu_log.h>
#include <ebisu_socket.h>
#include <ebisu_mqtt.h>
#include <ebisu_system.h>
#include "kii_task_callback.h"
#include <ebisu_clock.h>

#include <jkii.h>
#include <stdint.h>
/* The library is compiled with hidden visibility, so what this header declares
   is exactly what the shared object exports. */
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC visibility push(default)
#endif


#ifdef __cplusplus
extern "C" {
#endif

/**
 * \brief MQTT task name.
 * The name task_create of the system set by kii_set_system() is given.
 */
#define KII_TASK_NAME_MQTT "kii_mqtt_task"

/**
 * \brief How long, in milliseconds, the MQTT task waits for a packet at a time
 * while kii_mqtt_publish() may give it a message, with a socket that has
 * recv_wait.
 *
 * The task sends a message given during a turn when the turn ends, so a
 * shorter one has it sent sooner, and wakes the task more often. It can be
 * defined otherwise when kii is built, as 1 or more.
 */
#ifndef KII_MQTT_RECV_WAIT_TURN_MS
#define KII_MQTT_RECV_WAIT_TURN_MS 100
#endif

/* Sizes of the fixed buffers embedded in the types below. Each includes the
 * terminating null, so the longest value a field can hold is one less. */

/** \brief Size of kii_author_t::author_id. */
#define KII_AUTHOR_ID_MAX_SIZE 128
/* The sizes of the tokens, and of kii_mqtt_endpoint_t's fields below, can be
 * defined otherwise, for a server that issues longer tokens or a broker that
 * gives longer fields: alike for kii and everything using it, as they change
 * the layout of kii_author_t, kii_mqtt_endpoint_t and kii_t. A session's
 * renewal needs as much more room, KII_SESSION_RENEW_BUFF_SIZE, as its
 * response carries the tokens, and, by onboarding again, the endpoint. A token
 * longer than its size fails the login, onboarding or renewal that got it
 * with KII_ERR_TOO_LARGE_DATA. With CMake, each is set as a CMake variable of
 * the same name, which kii's target and pkg-config file then define for what
 * is built against kii, installed or not. */
/** \brief Size of kii_author_t::access_token. */
#ifndef KII_TOKEN_MAX_SIZE
#define KII_TOKEN_MAX_SIZE 128
#endif
/** \brief Size of kii_author_t::refresh_token. */
#ifndef KII_REFRESH_TOKEN_MAX_SIZE
#define KII_REFRESH_TOKEN_MAX_SIZE 128
#endif
/** \brief Size of kii_mqtt_endpoint_t::username. */
#ifndef KII_USERNAME_MAX_SIZE
#define KII_USERNAME_MAX_SIZE 64
#endif
/** \brief Size of kii_mqtt_endpoint_t::password. */
#ifndef KII_PASSWORD_MAX_SIZE
#define KII_PASSWORD_MAX_SIZE 128
#endif
/** \brief Size of kii_mqtt_endpoint_t::topic. */
#ifndef KII_TOPIC_MAX_SIZE
#define KII_TOPIC_MAX_SIZE 64
#endif
/** \brief Size of kii_mqtt_endpoint_t::host. */
#ifndef KII_HOST_MAX_SIZE
#define KII_HOST_MAX_SIZE 64
#endif
/** \brief Size of kii_object_id_t::id. */
#define KII_OBJECT_ID_MAX_SIZE 64
/** \brief Size of kii_installation_id_t::id. */
#define KII_INSTALLATION_ID_MAX_SIZE 64
/**
 * \brief Size of the application ID field written by kii_set_app_id().
 *
 * A longer application ID is truncated to fit.
 */
#define KII_APP_ID_MAX_SIZE 128
/**
 * \brief Size of the application host field written by kii_set_site().
 *
 * A longer host, including a custom one passed to kii_set_site(), is truncated
 * to fit.
 */
#define KII_APP_HOST_MAX_SIZE 128
/** \brief Size of the buffer holding the ETag of the last response. */
#define KII_ETAG_MAX_SIZE 64
/**
 * \brief Size of the buffer holding the method of the request being prepared.
 *
 * A call whose method doesn't fit, with its terminating NUL, fails with
 * KII_ERR_TOO_LARGE_DATA, sending nothing.
 */
#define KII_METHOD_MAX_SIZE 16
/**
 * \brief Size of the buffer holding the path of the request being prepared.
 *
 * A call whose path doesn't fit, with its terminating NUL, fails with
 * KII_ERR_TOO_LARGE_DATA, sending nothing.
 */
#define KII_PATH_MAX_SIZE 256

/**
 * \brief Size of the request header buffer kii allocates for a request, when
 * kii_set_req_header_buff() gave none: enough for kii's headers and a
 * renewal's at their longest, with room for some of the application's.
 *
 * It can be defined otherwise when kii is built, as 1 or more. It changes no
 * type's layout, so what is built against kii needn't define it alike.
 */
#ifndef KII_REQ_HEADER_BUFF_SIZE
#define KII_REQ_HEADER_BUFF_SIZE (1024 + KII_TOKEN_MAX_SIZE)
#endif

/**
 * \brief Room a session's renewal needs for its request and response, at their
 * longest: by onboarding again, whose response carries the MQTT endpoint, or
 * through the token endpoint, whichever needs more.
 *
 * A renewal takes what it needs, this at most, after the body of the request it
 * renews for, in the buffer set by kii_set_buff(), or else in the buffer set by
 * kii_session_set_renew_buff(), or else in one kii allocates. With the sizes
 * above as they are, it is 1152 bytes.
 */
#define KII_SESSION_RENEW_BUFF_SIZE \
    ((KII_AUTHOR_ID_MAX_SIZE + KII_TOKEN_MAX_SIZE + KII_INSTALLATION_ID_MAX_SIZE + \
      KII_USERNAME_MAX_SIZE + KII_PASSWORD_MAX_SIZE + KII_TOPIC_MAX_SIZE + \
      KII_HOST_MAX_SIZE + 512) > \
     (KII_AUTHOR_ID_MAX_SIZE + KII_TOKEN_MAX_SIZE + KII_REFRESH_TOKEN_MAX_SIZE + 256) ? \
     (KII_AUTHOR_ID_MAX_SIZE + KII_TOKEN_MAX_SIZE + KII_INSTALLATION_ID_MAX_SIZE + \
      KII_USERNAME_MAX_SIZE + KII_PASSWORD_MAX_SIZE + KII_TOPIC_MAX_SIZE + \
      KII_HOST_MAX_SIZE + 512) : \
     (KII_AUTHOR_ID_MAX_SIZE + KII_TOKEN_MAX_SIZE + KII_REFRESH_TOKEN_MAX_SIZE + 256))

/** \brief Size of kii_ti_firmware_version_t::firmware_version. */
#define KII_FIRMWARE_VERSION_MAX_SIZE 128

/**
 * \brief Callback writes data.
 *
 * Used to propagate response body.
 * The callback is called multiple times until the whole response body is propagated.
 *
 * Following APIs require this callback implementation since the response body could be large.
 * - kii_download_object_body()
 *
 * If you dealing with file, You may open the file before the API call and
 * close after returned.
 *
 * \param [in] buff Buffer stores data to be written.
 * You need to determine its size by size argument since null termination is not ensured.
 * \param [in] size Size of the data chunk requested to write.
 * \param [in] userdata Context object pointer set by APIs requires this callback.
 * \return Size actually written. If the returned value and size argument value is different,
 * API execution is aborted and API returns KII_ERR_WRITE_CALLBACK.
 */
typedef size_t (*KII_CB_WRITE)(char *buff, size_t size, void *userdata);
/**
 * \brief Callback read data.
 *
 * Used to propagate request body.
 * The callback is called multiple times until the implementation returns 0.
 *
 * Following APIs require this callback implementation since the request body could be large.
 * - kii_upload_object_body()
 * - kii_ti_put_state()
 * - kii_ti_put_bulk_states()
 * - kii_ti_patch_state()
 * - kii_ti_patch_bulk_states()
 *
 * If you dealing with file, You may open the file before the API call and
 * close after returned.
 *
 * \param [out] buffer Buffer stores data read.
 * \param [in] size Requested size to read.
 * \param [in] userdata Context object pointer set by APIs requires this callback.
 * \return Size actually read, at most size, or the API returns KII_ERR_FAIL.
 * Returning 0 indicates that whole data is read.
 */
typedef size_t (*KII_CB_READ)(char *buffer, size_t size, void *userdata);
/**
 * \brief Error codes definition.
 */
typedef enum kii_code_t
{
    KII_ERR_OK, /**< \brief Succeeded */
    KII_ERR_SOCK_CONNECT, /**< \brief Socket error in connection. */
    KII_ERR_SOCK_CLOSE, /**< \brief No longer returned: closing doesn't change a request's result. */
    KII_ERR_SOCK_SEND, /**< \brief Socket error in sending data. */
    KII_ERR_SOCK_RECV, /**< \brief Socket error in receiving data. */
    KII_ERR_HEADER_CALLBACK, /**< \brief Error in header callback. */
    KII_ERR_WRITE_CALLBACK, /**< \brief Error in a write callback the application gave. */
    KII_ERR_ALLOCATION, /**< \brief Error in memory allocation. */
    KII_ERR_TOO_LARGE_DATA, /**< \brief Data is larger than expected, as a response too large for the buffer set by kii_set_buff() is. */
    KII_ERR_RESP_STATUS, /**< \brief REST API returns error status code. */
    KII_ERR_PARSE_JSON, /**< \brief Failed to parse the response's JSON. */
    KII_ERR_FAIL, /**< \brief Other errors. */
    /* Added after KII_ERR_FAIL so that the codes above keep their values. */
    KII_ERR_CREATE_TASK, /**< \brief Error in creating task. */
    /** \brief The request took longer than kii_set_request_timeout() allows. */
    KII_ERR_TIMEOUT,
    /** \brief The response isn't HTTP kii can read: its status line isn't
     * one, or its framing doesn't say where its body ends. */
    KII_ERR_INVALID_RESPONSE
} kii_code_t;

/** \brief Represents scope of bucket/ topic. */
typedef enum kii_scope_type_t
{
    KII_SCOPE_APP, /**< \brief App scope */
    KII_SCOPE_USER, /**< \brief User scope */
    KII_SCOPE_GROUP, /**< \brief Group scope */
    KII_SCOPE_THING /**< \brief Thing scope */
} kii_scope_type_t;

/** \brief Represents bucket */
typedef struct kii_bucket_t
{
    kii_scope_type_t scope; /**< \brief Scope of the bucket. */
    const char *scope_id; /**< \brief ID of the scope. (eg. User ID, Thing ID, etc.) */
    const char *bucket_name; /**< \brief Name of the bucket. */
} kii_bucket_t;

/** \brief Represents topic */
typedef struct kii_topic_t {
    kii_scope_type_t scope; /**< \brief Scope of the topic. */
    const char* scope_id; /**< \brief ID of the scope. (App/ User/ Group/ Thing ID) */
    const char* topic_name; /**< \brief Name of the topic. */
} kii_topic_t;

/** \brief Represents author of API. */
typedef struct kii_author_t
{
    /** \brief ID of the author. */
    char author_id[KII_AUTHOR_ID_MAX_SIZE];
    /** \brief Access token of the author. */
    char access_token[KII_TOKEN_MAX_SIZE];
    /**
     * \brief Refresh token of the author.
     *
     * Empty when the server issued none. Only used through a kii_session_t.
     */
    char refresh_token[KII_REFRESH_TOKEN_MAX_SIZE];
} kii_author_t;

/**
 * \brief Called when the tokens held by a session change.
 *
 * Called after a login, onboarding or registration through any kii_t attached
 * to the session, and after every renewal of the access token.
 *
 * A refresh token can be used only once: renewing it invalidates the previous
 * access token and refresh token. An author saved before the change can
 * therefore no longer be renewed, so to restore the session after a restart
 * the implementation must save the author before returning.
 *
 * Called with the session lock held. The implementation must not call ebisu
 * APIs.
 *
 * \param [in] author The author now held by the session.
 * \param [in] userdata Context object pointer passed to
 * kii_session_set_cb_author_updated().
 */
typedef void (*KII_CB_AUTHOR_UPDATED)(const kii_author_t* author, void* userdata);

/** \brief How a session renews the token it holds. */
typedef enum kii_renew_mode_t {
    /** \brief Through Kii Cloud's token endpoint: with the refresh token, or
     * with the thing's password when there is none or it is refused. */
    KII_RENEW_BY_TOKEN_ENDPOINT,
    /** \brief By onboarding again through Thing-IF, with the thing's
     * credentials. */
    KII_RENEW_BY_ONBOARDING
} kii_renew_mode_t;

/**
 * \brief Tokens shared by the kii_t instances acting as the same thing.
 *
 * Renews the access token when it is close to expiry or the server refuses
 * it, the way it was obtained:
 * - one onboarding obtained, by onboarding again through Thing-IF with the
 *   thing's credentials;
 * - one a login or registration obtained, with the refresh token first, and
 *   by logging in with the thing's credentials when there is none or the
 *   server rejects it.
 *
 * A request whose body was built in the buffer set by kii_set_buff() is then
 * sent again; see kii_set_session().
 *
 * Every kii_t acting as the thing must use the same session: a refresh
 * invalidates the previous tokens, which would fail the requests of a kii_t
 * holding its own copy, and sharing renews once for all of them.
 *
 * Initialize with kii_session_init(), set the lock and the clock, then attach
 * with kii_set_session(). Built with EBISU_NO_SESSION, as -DEBISU_SESSION=OFF
 * builds it, none can be attached.
 */
typedef struct kii_session_t {
    kii_author_t _author; /**< \private */
    /** \private Incremented whenever _author changes. */
    uint32_t _generation;
    /** \private Whether _author is renewed ahead of expiry, which needs its
     * lifetime. */
    bool _renew_at_known;
    /** \private The monotonic time _author was stored at. */
    uint64_t _stored_at_ms;
    /** \private How long after _stored_at_ms it is renewed. */
    uint64_t _renew_after_ms;
    /** \private Renewals of it ahead of expiry that failed in a row. */
    uint32_t _renew_failures;
    /** \private The monotonic time the last of them failed at. */
    uint64_t _renew_failed_at_ms;
    /** \private How _author is renewed. */
    kii_renew_mode_t _renew_mode;
    const char* _vendor_thing_id; /**< \private */
    const char* _password; /**< \private */
    /** \private How long after _password_refused_at_ms _password is tried
     * again, or 0 unless the server refused it the last time it was tried. */
    uint64_t _password_wait_ms;
    /** \private The monotonic time the server last refused _password at. */
    uint64_t _password_refused_at_ms;
    /** \private The refusals of _password in a row, which lengthen the wait. */
    uint32_t _password_refusals;
    KII_CB_AUTHOR_UPDATED _cb_author_updated; /**< \private */
    void* _author_updated_data; /**< \private */
    ebisu_lock_t* _lock; /**< \private */
    ebisu_system_t* _system; /**< \private */
    /** \private The room renewals take when a request's body leaves too
     * little, as kii_session_set_renew_buff() set it, or NULL. */
    char* _renew_buff;
    size_t _renew_buff_size; /**< \private */
} kii_session_t;

/** \brief Represents MQTT endpoint. */
typedef struct kii_mqtt_endpoint_t {
    char username[KII_USERNAME_MAX_SIZE]; /**< \brief Username used to connect. */
    char password[KII_PASSWORD_MAX_SIZE]; /**< \brief Password used to connect. */
    char topic[KII_TOPIC_MAX_SIZE]; /**< \brief Topic ID to be subscribed. */
    char host[KII_HOST_MAX_SIZE]; /**< \brief Host address */
    /**
     * \brief Port number used for non-secure connection.
     * Highly recommend use port_ssl.
     */
    uint16_t port_tcp;
    /**
     * \brief Port number used for secure connection.
     */
    uint16_t port_ssl;
    /**
     * \brief Obsoleted parameter. Ignore it.
     */
    uint32_t ttl;
} kii_mqtt_endpoint_t;

/** \brief Versions of MQTT the push task can speak. */
typedef enum kii_mqtt_version_t {
    /** \brief MQTT 3.1.1, the default. */
    KII_MQTT_VERSION_3_1_1,
    /** \brief MQTT 3.1, which 1.x spoke, for a broker with nothing later. */
    KII_MQTT_VERSION_3_1
} kii_mqtt_version_t;

/**
 * \brief Represents object ID.
 */
typedef struct kii_object_id_t {
    char id[KII_OBJECT_ID_MAX_SIZE]; /**< \brief Object ID */
} kii_object_id_t;

/**
 * \brief Represents installation ID.
 */
typedef struct kii_installation_id_t {
    char id[KII_INSTALLATION_ID_MAX_SIZE]; /**< \brief Installation ID */
} kii_installation_id_t;

struct kii_t;

/**
 * \brief What the MQTT task tells the callback set by kii_set_cb_mqtt_event().
 *
 * Each comes with a detail, which the event says the meaning of.
 */
typedef enum kii_mqtt_event_t {
    /** \brief Installing push failed. The detail is the response's HTTP
     * status, or 0 without a response. */
    KII_MQTT_EVENT_INSTALL_FAILED,
    /** \brief Getting the endpoint failed, or onboarding again for it. The
     * detail is as for KII_MQTT_EVENT_INSTALL_FAILED. */
    KII_MQTT_EVENT_ENDPOINT_FAILED,
    /** \brief Connecting to the broker failed. The detail is how many
     * attempts in a row have. */
    KII_MQTT_EVENT_CONNECT_FAILED,
    /** \brief The broker answered CONNECT. The detail is CONNACK's return
     * code: 0 when it accepted, 1 for a protocol version it doesn't speak, 2
     * for an identifier it refused, 3 when it is unavailable, 4 for bad
     * credentials and 5 when not authorized. */
    KII_MQTT_EVENT_CONNACK,
    /** \brief The broker answered SUBSCRIBE. The detail is SUBACK's return
     * code: the QoS it granted, or 0x80 when it refused. */
    KII_MQTT_EVENT_SUBACK,
    /** \brief Sending to the broker failed. The detail is the task's state, a
     * kii_mqtt_task_state_t, which says what the MQTT client was doing:
     * KII_MQTT_ST_SOCK_CONNECT for connect, KII_MQTT_ST_RECV_SUBACK for
     * subscribe, KII_MQTT_ST_RECV_READY for wait, which sends PINGREQ and
     * PUBACK, or KII_MQTT_ST_SEND_PUBLISH. */
    KII_MQTT_EVENT_SEND_FAILED,
    /** \brief Receiving from the broker failed, or ended partway through a
     * packet, the connection lost, or gave a remaining length MQTT doesn't
     * allow: longer than four bytes, or than it takes. The detail is the
     * task's state, as for KII_MQTT_EVENT_SEND_FAILED. */
    KII_MQTT_EVENT_RECV_FAILED,
    /** \brief The broker closed the connection while the task waited for a
     * message. The detail is 0. */
    KII_MQTT_EVENT_CLOSED_BY_BROKER,
    /** \brief A packet the task can't take where it came, or that MQTT 3.1.1
     * doesn't allow a broker to send, and the task reconnects:
     * - anything but CONNACK first, anything but SUBACK or a message after
     *   SUBSCRIBE, and anything but a message, PINGRESP, or the PUBACK of the
     *   message kii_mqtt_publish() had sent at QoS 1, after SUBACK;
     * - a packet whose type has other flags than MQTT gives it;
     * - a CONNACK, a SUBACK, a PINGRESP or a PUBACK of another length than its
     *   type has;
     * - CONNACK's reserved acknowledge flags, or Session Present on a refusal
     *   or for a clean session;
     * - SUBACK for another subscription, or with a reserved return code or a
     *   QoS higher than asked for;
     * - a message at QoS 2 or more, or with DUP at QoS 0.
     *
     * The detail is the packet's first byte, its type and flags. */
    KII_MQTT_EVENT_UNEXPECTED_PACKET,
    /** \brief A PINGREQ was still unanswered when the next was due. The detail
     * is the keep-alive, in seconds. */
    KII_MQTT_EVENT_PING_TIMEOUT,
    /** \brief A message too large for the MQTT client's room, kmqtt's buffer
     * set by kmqtt_set_buff(kmqtt_t*, char*, size_t), was dropped. The detail
     * is its length, after its fixed header. */
    KII_MQTT_EVENT_MESSAGE_TOO_LARGE,
    /** \brief A message whose topic, or packet identifier, didn't fit in it,
     * or that MQTT doesn't allow: an empty topic, one with a wildcard, U+0000
     * or ill-formed UTF-8, or a packet identifier of 0. Of a message too large
     * for the buffer, only the topic's length is checked. The task drops it
     * and reconnects. The detail is its length. */
    KII_MQTT_EVENT_MESSAGE_MALFORMED
} kii_mqtt_event_t;

/**
 * \brief Told what happens in the MQTT task, for diagnostics.
 *
 * Called in the task, as it happens, before what follows: the reconnection,
 * the wait or the exit. It must return soon, and not use the kii_t but with
 * kii_get_mqtt_sock_error(), which, after KII_MQTT_EVENT_CONNECT_FAILED,
 * _SEND_FAILED or _RECV_FAILED, says why, whatever the MQTT client.
 *
 * \param [in] event What happened.
 * \param [in] detail More of it, as the event says.
 * \param [in] userdata Given to kii_set_cb_mqtt_event().
 */
typedef void (*KII_CB_MQTT_EVENT)(kii_mqtt_event_t event, uint32_t detail, void* userdata);

/** \brief Qualities of service the push task can subscribe with. */
typedef enum kii_mqtt_qos_t {
    /** \brief At most once, the default. A message the broker has no
     * connection to send on is lost. */
    KII_MQTT_QOS_0,
    /** \brief At least once. The broker sends a message again until the task
     * acknowledges it, so a message can arrive twice. */
    KII_MQTT_QOS_1
} kii_mqtt_qos_t;

/**
 * \brief A message the MQTT task received: what its PUBLISH packet carried.
 *
 * The pointers are into the MQTT client's room: kmqtt's buffer set by
 * kmqtt_set_buff(kmqtt_t*, char*, size_t).
 */
typedef struct kii_mqtt_message_t {
    /** \brief The topic it was published on, terminated: the subscription's,
     * or one it matches when it has wildcards. MQTT has it in UTF-8, not
     * empty, and without wildcards or U+0000. */
    const char* topic;
    /** \brief The topic's length in bytes, without the terminator. */
    size_t topic_length;
    /** \brief The payload, as it was published. It may hold any byte, and
     * isn't terminated. */
    const char* payload;
    /** \brief The payload's length in bytes. It may be 0. */
    size_t payload_length;
    /** \brief The QoS the broker sent it at. */
    kii_mqtt_qos_t qos;
    /** \brief Whether the broker sent it as the message it keeps for the
     * topic, as it does when the subscription is made, rather than as it was
     * published. It may have been published long before. */
    bool retain;
    /** \brief Whether the broker says it sent it before, without the task's
     * acknowledging it, as it does on a new connection that keeps the session.
     * Only at QoS 1. The callback may have had it already: the task
     * acknowledges a message once the callback returns, and the connection can
     * be lost before. */
    bool dup;
    /** \brief Its packet identifier at QoS 1, or 0 at QoS 0, which has none.
     * Sent again, a message has the one it had. Once the task acknowledges a
     * message, the broker may give its identifier to another. */
    uint16_t packet_id;
} kii_mqtt_message_t;

/**
 * \brief Called with each message the MQTT task receives.
 *
 * Called in the task. Once it returns, the task acknowledges the message if it
 * is at QoS 1, and goes on receiving.
 *
 * \param [in] message The message. It, and what it points to, are good until
 * the callback returns.
 * \param [in] userdata Given to kii_set_cb_mqtt_message().
 */
typedef void (*KII_CB_MQTT_MESSAGE)(const kii_mqtt_message_t* message, void* userdata);

/**
 * \brief A last will: the message the broker is to publish if the connection is
 * lost, rather than ended with DISCONNECT, as the task ends it when it stops.
 * Whether the broker publishes it, and who receives it, is the broker's.
 */
typedef struct kii_mqtt_will_t {
    /** \brief The topic it is published on, terminated, at most 65535 bytes. */
    const char* topic;
    /** \brief The message, message_length bytes, which need not be text. */
    const char* message;
    /** \brief The message's length, at most 65535. */
    size_t message_length;
    /** \brief The QoS it is published at. */
    kii_mqtt_qos_t qos;
    /** \brief Whether the broker keeps it for those who subscribe later. */
    bool retain;
} kii_mqtt_will_t;

/**
 * \brief Asked for new credentials when the broker refuses those of a task
 * started with kii_start_mqtt_task_with_endpoint().
 *
 * Called in the task, after a CONNACK refusing them, with code 4 or 5. Write
 * the new ones, or anything else of the endpoint that changes, into endpoint,
 * each field terminated within its array, and return true to connect with
 * them, after a wait as for any failed attempt. Return false to end the task
 * with KII_MQTT_ERR_CREDENTIALS. It must not use the kii_t.
 *
 * \param [in, out] endpoint What the task connected with, to be changed.
 * \param [in] userdata Given to kii_set_cb_mqtt_credentials().
 * \return Whether to connect again with endpoint.
 */
typedef bool (*KII_CB_MQTT_CREDENTIALS)(kii_mqtt_endpoint_t* endpoint, void* userdata);

/** \private The request a call prepares, which it sends through the
 * kii_t's ebisu_http_t. */
typedef struct kii_req_t {
    /** \private The method, terminated. */
    char method[KII_METHOD_MAX_SIZE];
    /** \private The host: the kii_t's, or one given to the call, which
     * lasts as long as the call. NULL before one is set. */
    const char* host;
    /** \private The port, or 0 for the scheme's. */
    uint16_t port;
    /** \private The path, percent-encoded, terminated. */
    char path[KII_PATH_MAX_SIZE];
    /** \private The body's length, or EBISU_HTTP_BODY_LENGTH_UNKNOWN. */
    size_t body_length;
    /** \private What gives the body: kii's own, from _rw_buff, or the
     * caller's. */
    KII_CB_READ read;
    void* read_data; /**< \private */
    /** \private What takes the response's body: kii's own, into _rw_buff,
     * or the caller's. */
    KII_CB_WRITE write;
    void* write_data; /**< \private */
} kii_req_t;

/** \private What the last request's response said, as the kii_t's
 * ebisu_http_t told it. */
typedef struct kii_resp_t {
    /** \private Its status, or 0 for none. */
    uint16_t status;
    /** \private Whether a header of it didn't reach kii. */
    bool header_skipped;
    /** \private Why the connection failed, and more of it. */
    ebisu_sock_error_t sock_error;
    long sock_error_detail; /**< \private */
    /** \private The time its Date header stated. */
    ebisu_http_date_t date;
} kii_resp_t;

/**
 * \brief Stores data/ callbacks used by kii module.
 */
typedef struct kii_t {
    /** \private The HTTP client requests are sent through, or NULL. */
    ebisu_http_t* _http;
    /** \private The request being prepared. */
    kii_req_t _req;
    /** \private What the last response said. */
    kii_resp_t _resp;
    /** \private Whether requests go in plain HTTP. */
    bool _insecure_http;
    /** \private The port of the site, or 0 for the scheme's. */
    uint16_t _http_port;
    /** \private The longest a request may take, in milliseconds, or 0. */
    uint32_t _req_timeout_ms;
    /** \private What a request gives the HTTP client and gets back from it,
     * filled for each, and kept here rather than on the stack of the call:
     * the tasks of a device that make requests have little to spare. */
    ebisu_http_request_t _http_request;
    ebisu_http_handler_t _http_handler; /**< \private */
    ebisu_http_response_t _http_response; /**< \private */
	kii_author_t _author; /**< \private */
	char _app_id[KII_APP_ID_MAX_SIZE]; /**< \private */
	char _app_host[KII_APP_HOST_MAX_SIZE]; /**< \private */

    /** \private The MQTT client the push task drives, or NULL. */
    ebisu_mqtt_t* _mqtt;

    ebisu_system_t* _system; /**< \private */

    KII_CB_TASK_CONTINUE _cb_task_continue; /**< \private */
    void* _task_continue_data; /**< \private */

    KII_CB_TASK_EXIT _cb_task_exit; /**< \private */
    void* _task_exit_data; /**< \private */

    KII_CB_MQTT_EVENT _cb_mqtt_event; /**< \private */
    void* _mqtt_event_data; /**< \private */
    /** \private Why the MQTT client's connection failed, as it said, for
     * kii_get_mqtt_sock_error(). */
    ebisu_sock_error_t _mqtt_sock_error;
    long _mqtt_sock_error_detail; /**< \private */
    ebisu_logger_t* _logger; /**< \private */

    KII_CB_MQTT_MESSAGE _cb_mqtt_message; /**< \private */
    void* _mqtt_message_data; /**< \private */


    kii_mqtt_qos_t _mqtt_qos; /**< \private */
    const kii_mqtt_will_t* _mqtt_will; /**< \private */
    /** \private The client identifier, or NULL for the endpoint's topic. */
    const char* _mqtt_client_id;
    /** \private Whether the task connects with _mqtt_endpoint, as
     * kii_start_mqtt_task_with_endpoint() started it, rather than by push's
     * own flow. */
    bool _mqtt_endpoint_given;
    /** \private The endpoint the task connects with: the application's, from
     * the last kii_start_mqtt_task_with_endpoint(), or the one the last
     * kii_ti_onboard() returned, while _onboarded_thing_id names its thing.
     * One copy serves both, the application's replacing onboarding's. */
    kii_mqtt_endpoint_t _mqtt_endpoint;
    KII_CB_MQTT_CREDENTIALS _cb_mqtt_credentials; /**< \private */
    void* _mqtt_credentials_data; /**< \private */
    bool _mqtt_clean_session; /**< \private */

    uint16_t _keep_alive_interval; /**< \private */
    bool _push_task_running; /**< \private */
    /** \private The longest wait between the push task's attempts to reach
     * the cloud, in milliseconds, or 0 for five minutes. */
    uint32_t _mqtt_retry_wait_max_ms;
    /** \private Guards what kii_mqtt_publish() and the task share, below. */
    ebisu_lock_t* _mqtt_lock;
    /** \private Held by the push task for each HTTP request of its own, or
     * NULL. */
    ebisu_lock_t* _http_lock;
    /** \private Whether kii_mqtt_publish() may give the task a message: from
     * when the task is started until it ends. */
    bool _mqtt_pub_open;
    /** \private Where the message kii_mqtt_publish() gave the task is, one of
     * kii_mqtt_task.h's KII_MQTT_PUB_ values. */
    uint8_t _mqtt_pub_state;
    /** \private That message. Its topic and payload are the caller's. */
    kii_mqtt_message_t _mqtt_pub;
    /** \private What kii_mqtt_publish() returns for it, once it is done. */
    kii_code_t _mqtt_pub_result;

    char* _rw_buff; /**< \private */
    size_t _rw_buff_size; /**< \private */
    size_t _rw_buff_req_size; /**< \private */
    size_t _rw_buff_read; /**< \private */
    size_t _rw_buff_written; /**< \private */

    /* What kii_set_req_header_buff() gave, or NULL. */
    char* _req_header_buff; /**< \private */
    size_t _req_header_buff_size; /**< \private */
    /* The request's headers, lines one after the other, each with its CRLF,
     * as ebisu_http_request_t takes them: in _req_header_buff, or in a buffer
     * allocated for the request. NULL before the request's first header. */
    char* _req_headers; /**< \private */
    size_t _req_headers_size; /**< \private */
    size_t _req_headers_len; /**< \private */
    bool _req_headers_allocated; /**< \private */

    char _etag[KII_ETAG_MAX_SIZE]; /**< \private */
    /** \private Whether the last response had an ETag longer than _etag
     * holds, which isn't kept. */
    bool _etag_lost;
    /** \private Whether the last response's Content-Type is one Kii gives its
     * own errors, `application/vnd.kii.<name>+json`. */
    bool _resp_kii_error;
    /** \private The last response's X-Step-Count, or -1. */
    int64_t _resp_step_count;
    /** \private The last response's X-Environment-Version, or -1. */
    int64_t _resp_environment_version;

    bool _insecure_mqtt; /**< \private */
    kii_mqtt_version_t _mqtt_version; /**< \private */
    bool _use_m_0_header; /**< \private */

    kii_session_t* _session; /**< \private */
    /** \private Where the time each response states is kept, or NULL. */
    ebisu_clock_t* _clock;
    /** \private kii_session_t::_generation of the token copied into _author. */
    uint32_t _session_generation;
    /** \private Whether the request being performed carries the session's
     * token. */
    bool _session_request;
    /** \private Whether the last request performed was refused for the
     * session's token, which was then renewed without sending the request
     * again. */
    bool _session_refused;
    /** \private Whether kii_set_clock() was called, NULL meaning no clock is
     * meant. */
    bool _clock_set;
    /** \private Whether the warning of a kii_t given no clock, while the
     * system's takes the time from servers, was logged. */
    bool _clock_warned;
    /** \private Where in _rw_buff the response body is being written: past
     * the request's body while a 403 to a request carrying the session's
     * token is read, as it may refuse the token and have the request sent
     * again, and otherwise 0. */
    size_t _resp_offset;
    /** \private Whether the request being prepared streams its body through
     * callbacks of the caller's rather than through _rw_buff, so that it
     * cannot be sent again from here. */
    bool _req_streamed;
    /** \private The callback kii_download_object_body() was given, and its
     * context: kii's own stands before it, and hands it a 2xx response's body
     * alone. */
    KII_CB_WRITE _download_cb;
    void* _download_data; /**< \private */
    /** \private Whether an error's body had more than _rw_buff has room for,
     * and the rest of it is left out. */
    bool _download_cut;

    /** \private The installation of the endpoint onboarding returned. */
    kii_installation_id_t _onboarded_installation_id;
    /** \private The thing the last kii_ti_onboard() returned _mqtt_endpoint
     * for, or empty when _mqtt_endpoint holds none of onboarding's: the last
     * onboarding returned none, or the application's replaced it. */
    char _onboarded_thing_id[KII_AUTHOR_ID_MAX_SIZE];
} kii_t;

/**
 * \brief Initializes kii_t instance.
 * \param [out] kii kii_t instance.
 */
void kii_init(
        kii_t* kii);

/**
 * \brief Set the site: the host of the application's API.
 *
 * As the application's settings give it, such as "api-jp.kii.com" for Kii
 * Cloud's public site. A site of its own has a host of its own. "JP", which
 * 1.x took for the public site, still gives "api-jp.kii.com".
 * \param [out] kii kii_t instance.
 * \param [in] site Host name of the site, which is copied.
 */
void kii_set_site(
        kii_t* kii,
        const char* site);

/**
 * \brief Set Application ID.
 *
 * Kii's application IDs are letters and digits. With one of anything else, or
 * none, every request fails with KII_ERR_FAIL, sending nothing: the ID is a
 * segment of its path.
 *
 * \param [out] kii kii_t instance.
 * \param [in] app_id Application ID published by Kii.
 */
void kii_set_app_id(
		kii_t* kii,
		const char* app_id);

/**
 * \brief Enable insecure HTTP connection.
 *
 * HTTP over ssl/tls is used by default.
 * If you need to use HTTP over plain tcp,
 * you need to call this method.
 * \param [out] kii kii_t instance.
 * \param [in] enable_insecure_http true indicates using insecure connection.
 */
void kii_enable_insecure_http(
        kii_t* kii,
        bool enable_insecure_http);

/**
 * \brief Set the port of the site set by kii_set_site().
 *
 * By default, requests go to the scheme's own port: 443, or 80 with
 * kii_enable_insecure_http(). A site served on another port, such as one of
 * the application's own behind a proxy, needs it set. Requests to another
 * host, a normalizer host given to kii_ti_put_state() or the other state
 * calls, go to the scheme's own port all the same.
 *
 * \param [out] kii kii_t instance.
 * \param [in] port The port, or 0, the default, for the scheme's own.
 */
void kii_set_http_port(kii_t* kii, uint16_t port);

/**
 * \brief Enable insecure MQTT connection.
 *
 * MQTT over ssl/tls is used by default.
 * If you need to use MQTT over plain tcp,
 * you need to call this method. The MQTT socket then has to be one of plain
 * TCP, such as platform's ebisu_posix_tcp_socket_t or
 * ebisu_win32_tcp_socket_t, and it connects to the endpoint's port_tcp.
 * \param [out] kii kii_t instance.
 * \param [in] enable_insecure_mqtt true indicates using insecure connection.
 */
void kii_enable_insecure_mqtt(
        kii_t* kii,
        bool enable_insecure_mqtt);

/**
 * \brief Set the version of MQTT the push task speaks.
 *
 * MQTT 3.1.1 by default, which is what brokers expect today, Kii Cloud's
 * among them. A broker that refuses it answers CONNECT with return code 1,
 * unacceptable protocol version, and the task goes on trying: for one with
 * nothing later, set MQTT 3.1, which 1.x spoke. Set it before starting the
 * task.
 *
 * \param [out] kii kii_t instance.
 * \param [in] version The version.
 */
void kii_set_mqtt_version(
        kii_t* kii,
        kii_mqtt_version_t version);


/**
 * \brief Authorize thing with vendor thing id and password.
 * After the authentication, access token is stored in
 * kii instance and used to authorize other API calls.

 * \param [in,out] kii kii_t instance.
 * \param [in] vendor_thing_id Thing identifier given by the vendor.
 * \param [in] password Password of the thing given by the vendor.
 * \return kii_code_t.
 */
kii_code_t kii_auth_thing(
		kii_t* kii,
		const char* vendor_thing_id,
		const char* password);

/**
 * \brief Register a new thing.
 * After the registration, access token is stored in
 * kii instance and used to authorize other API calls.

 * \param [in,out] kii kii_t instance.
 * \param [in] vendor_thing_id Thing identifier given by the vendor.
 * \param [in] thing_type Type of the thing given by the vendor.
 * \param [in] password Password of the thing given by the vendor.
 * \return kii_code_t.
 */
kii_code_t kii_register_thing(
		kii_t* kii,
		const char* vendor_thing_id,
		const char* thing_type,
		const char* password);

/**
 * \brief Copy the author: the thing's ID and its tokens.
 *
 * It is what kii_auth_thing(), kii_register_thing() or kii_ti_onboard()
 * obtained, and empty before any of them succeeds. With a session attached, it
 * is the session's, as kii_session_get_author() copies it, which another kii_t
 * attached to the session may have renewed since this one's last request.
 *
 * \param [in] kii kii_t instance.
 * \param [out] out_author The author is copied here.
 */
void kii_get_author(kii_t* kii, kii_author_t* out_author);

/**
 * \brief Get the thing's ID, as kii's own paths have it.
 *
 * It is the author's ID, as kii_get_author() copies it, without the tokens:
 * with a session attached, the session's, which another kii_t attached to it
 * may have changed since this one's last request, by onboarding or logging in.
 * A path given to kii_api_call_start() for the thing, such as one under
 * /thing-if/apps/{appID}/targets/thing:{thingID}, takes the ID from here, so
 * that it is the thing whose token the request's Authorization header carries.
 *
 * \param [in] kii kii_t instance.
 * \return The thing's ID, or "" before any author was obtained or set. It is
 * kii's copy, which stays as it is until the next call on kii.
 */
const char* kii_get_thing_id(kii_t* kii);

/**
 * \brief Initializes kii_session_t instance.
 *
 * The session starts with an empty author. Set it with kii_session_set_author()
 * when restoring a saved one, or obtain one by kii_auth_thing(),
 * kii_register_thing() or kii_ti_onboard() through an attached kii_t.
 *
 * \param [out] session kii_session_t instance.
 */
void kii_session_init(kii_session_t* session);

/**
 * \brief Set the lock guarding the session.
 *
 * Required before kii_set_session(). See ebisu_lock_ops_t for when the lock may
 * do nothing.
 *
 * \param [out] session kii_session_t instance.
 * \param [in] lock The lock. It has to outlive the session.
 */
void kii_session_set_lock(kii_session_t* session, ebisu_lock_t* lock);

/**
 * \brief Set the system whose monotonic clock the session times token expiry
 * with.
 *
 * Required before kii_set_session(). Its monotonic_ms is called only with the
 * session lock held.
 *
 * \param [out] session kii_session_t instance.
 * \param [in] system The system. It has to outlive the session.
 */
void kii_session_set_system(kii_session_t* session, ebisu_system_t* system);

/**
 * \brief Set the thing's credentials the session renews tokens with.
 *
 * A token onboarding obtained is renewed by onboarding again with them, so
 * without them it cannot be renewed at all. A token a login obtained is
 * renewed by logging in with them when there is no refresh token, or the server
 * rejects it: after it expired, after a renewal whose response was lost, or
 * after a restart with an author saved before the last renewal. Without them
 * such a session cannot recover.
 *
 * Where the application limits login attempts, each login the server refuses
 * counts against the thing, and enough of them lock it out for a while, the
 * right password included. So once the server refuses these credentials, the
 * session waits 5 to 10 minutes before trying them again, twice as long after
 * each further refusal, and at most 1 to 2 hours. Each thing waits its own
 * share of that, from its vendor thing ID, so that things the server refused
 * together don't all try again together. Meanwhile a request refused for its
 * token is reported as it would be without them. The wait ends when the server
 * accepts them, or when they are set again, which may be done at any time.
 *
 * The strings are not copied and must outlive the session, or remain valid
 * until replaced by setting them again.
 *
 * \param [out] session kii_session_t instance.
 * \param [in] vendor_thing_id Thing identifier given by the vendor.
 * \param [in] password Password of the thing given by the vendor.
 */
void kii_session_set_password(
        kii_session_t* session,
        const char* vendor_thing_id,
        const char* password);

/**
 * \brief Set the callback told about new tokens.
 *
 * \param [out] session kii_session_t instance.
 * \param [in] cb_author_updated Callback function pointer. See
 * KII_CB_AUTHOR_UPDATED.
 * \param [in] userdata Context object pointer passed to cb_author_updated.
 */
void kii_session_set_cb_author_updated(
        kii_session_t* session,
        KII_CB_AUTHOR_UPDATED cb_author_updated,
        void* userdata);

/**
 * \brief Set the author held by the session, typically one saved earlier.
 *
 * Its expiry is unknown, so it is used until the server refuses it.
 * KII_CB_AUTHOR_UPDATED is not called.
 *
 * \param [out] session kii_session_t instance.
 * \param [in] author Author to hold.
 */
void kii_session_set_author(kii_session_t* session, const kii_author_t* author);

/**
 * \brief Set how the session renews the token it holds.
 *
 * kii_ti_onboard() through an attached kii_t sets it to
 * KII_RENEW_BY_ONBOARDING, and kii_auth_thing() and kii_register_thing() to
 * KII_RENEW_BY_TOKEN_ENDPOINT, each for the token it obtains; renewals keep it.
 * Set it after kii_session_set_author() when restoring an author onboarding
 * obtained, which would otherwise be renewed through the token endpoint.
 *
 * \param [out] session kii_session_t instance.
 * \param [in] mode How to renew it. A value this version does not know is
 * ignored, and the mode left as it was.
 */
void kii_session_set_renew_mode(kii_session_t* session, kii_renew_mode_t mode);

/**
 * \brief Set the buffer renewals take when a request's body leaves them too
 * little room.
 *
 * A renewal for a request whose body was built in the buffer set by
 * kii_set_buff() takes the room after the body, so that the request can be
 * sent again. Where the body leaves less than the renewal needs,
 * KII_SESSION_RENEW_BUFF_SIZE at most, it takes this buffer instead, or,
 * without one, one kii allocates for it and frees once it is done. A renewal
 * that can have neither fails the request with KII_ERR_ALLOCATION, and renews
 * nothing; see kii_set_session().
 *
 * Every kii_t attached to the session uses it, one at a time, holding the
 * session's lock. KII_SESSION_RENEW_BUFF_SIZE bytes are enough: a renewal
 * whose response doesn't fit in a smaller one fails, as one would in the
 * buffer set by kii_set_buff(), its request not sent again. What renewals
 * write to it, the tokens among them, is cleared before the lock is released.
 *
 * Set it before attaching the session, and keep it until the session is no
 * longer used.
 *
 * \param [out] session kii_session_t instance.
 * \param [in] buff The buffer, or NULL for kii to allocate one when needed.
 * \param [in] buff_size Its size.
 */
void kii_session_set_renew_buff(kii_session_t* session, char* buff, size_t buff_size);

/**
 * \brief Copy the author held by the session.
 *
 * \param [in] session kii_session_t instance.
 * \param [out] out_author The author is copied here.
 */
void kii_session_get_author(kii_session_t* session, kii_author_t* out_author);

/**
 * \brief Attach a session, or detach it with NULL.
 *
 * With a session attached:
 * - Requests are authorized with the session's access token rather than one
 *   set on the kii_t.
 * - kii_auth_thing(), kii_register_thing() and kii_ti_onboard() store the
 *   tokens they obtain in the session.
 * - The access token is renewed shortly before it expires, and whenever the
 *   server refuses a request authorized with it: 403 with the errorCode
 *   WRONG_TOKEN, as Kii answers for a token that has expired or been
 *   replaced. Such a request is then sent again, provided its body was built
 *   in the buffer set by kii_set_buff() and the refusal fits in that buffer
 *   after the body. The renewal takes the room after the body, or, where
 *   that is less than it needs, the buffer set by
 *   kii_session_set_renew_buff(), or one kii allocates and frees: a request
 *   whose renewal can have none of them fails with KII_ERR_ALLOCATION, the
 *   token not renewed, and is not sent again. A request whose body was
 *   streamed, or whose refusal didn't fit after it, has the token renewed,
 *   and the API reports the 403 as it would without a session --
 *   KII_ERR_RESP_STATUS, or for kii_api_call_run() the status from
 *   kii_get_resp_status() -- without its body: calling it again uses the
 *   renewed token. Other responses, other 403s included, reach the caller as
 *   they would without a session.
 * - Shortly before it expires means from 5 minutes before, or a fifth of its
 *   lifetime if that is less, down to half of that, each thing its own share,
 *   from its ID, so that things whose tokens were issued together don't all
 *   renew them together.
 * - A renewal ahead of expiry that fails, as when the server can't be reached,
 *   isn't tried before every request: it is tried again after 15 to 30
 *   seconds, twice as long after each further failure, and at most 2.5 to 5
 *   minutes later, each thing its own share of the wait, from its ID. A token
 *   the server refuses is renewed at once all the same. One that can have no
 *   room without losing the body isn't made: the request goes with the token
 *   it has.
 * - A token issued without a lifetime, or with one that is not positive or
 *   exceeds UINT32_MAX seconds, is renewed only when refused. Onboarding
 *   issues neither a lifetime nor a refresh token, so its token is renewed
 *   when refused, by onboarding again with the credentials set by
 *   kii_session_set_password().
 * - A renewal runs inside the request that needed it and takes about 1.5 KB
 *   more stack than a request does.
 *
 * Every kii_t acting as the same thing must be attached to the same session.
 * Attaching replaces the author held by kii with the session's, so attach
 * before logging in or onboarding through kii, or give the session the author
 * with kii_session_set_author().
 *
 * Built with EBISU_NO_SESSION, as -DEBISU_SESSION=OFF builds it, kii has no
 * sessions: this refuses any but NULL, and a token the server refuses fails
 * the request as it does without one.
 *
 * \param [out] kii kii_t instance.
 * \param [in] session Session to attach, or NULL.
 * \return KII_ERR_FAIL if the session has no lock or clock set, or for any
 * session when built with EBISU_NO_SESSION.
 */
kii_code_t kii_set_session(kii_t* kii, kii_session_t* session);

/**
 * \brief Give a clock the time each response states.
 *
 * After each request, the date of its response, as kii_get_resp_date() gives
 * it, is given to the clock's stated: an ebisu_server_clock_t counts on from
 * it. Every kii_t of a device may share one clock,
 * ebisu_server_clock_set_lock() permitting. A clock that keeps the time itself,
 * the system's, has no stated, and is given nothing.
 *
 * The time is only as good as the connection it came through. So a kii_t with
 * kii_enable_insecure_http() gives the clock none, and one whose socket does
 * not check the server's certificate should not be given the clock.
 *
 * Until this is called, a kii_t gives no clock the time, not even the system's:
 * only the application knows whether the socket checks the server's
 * certificate, and so whether the time is good. When the system set with
 * kii_set_system() gives a clock that takes the time from servers, one with
 * stated, as an ebisu_server_clock_t set on the FreeRTOS system, the kii_t logs
 * a warning, once, at its first response over TLS that states a time: most
 * likely the application meant to set the clock here too. Called with NULL,
 * this says no clock is meant, and there is no warning.
 *
 * \param [out] kii kii_t instance.
 * \param [in] clock Clock to set, or NULL for none.
 * \return KII_ERR_FAIL if the clock has no now.
 */
kii_code_t kii_set_clock(kii_t* kii, ebisu_clock_t* clock);

/**
 * \brief Post Kii object.

 * \param [in,out] kii kii_t instance.
 * \param [in] bucket Specify the bucket to which the object is stored.
 * \param [in] object_data Key-Value pair of the object in json format.
 * \param [in] object_content_type Content-Type of the object. If null,
 * application/json will be applied.
 * \param [out] out_object_id Created object ID is written to the buffer
 * when succeeded to create new object.
 * Memory used for the struct and char array insidde
 * must be allocated/ free by the application.
 * \return kii_code_t. KII_ERR_TOO_LARGE_DATA, with out_object_id set, for an
 * object made whose ETag kii_get_etag() can't give: see there.
 */
kii_code_t kii_post_object(
		kii_t* kii,
		const kii_bucket_t* bucket,
		const char* object_data,
		const char* object_content_type,
		kii_object_id_t* out_object_id);

/**
 * \brief Put Kii object.

 * \param [in,out] kii kii_t instance.
 * \param [in] bucket Specify the bucket to which the object is stored.
 * \param [in] object_id Specify the id of the object.
 * \param [in] object_data Key-Value pair of the object in JSON format.
 * \param [in] object_content_type Content-Type of the object. If null,
 * application/json will be applied.
 * \param [in] opt_etag If specified, If-Match header is sent to the endpoint.
 * If NULL or empty, If-Match header is not sent.
 * \return  kii_code_t. KII_ERR_TOO_LARGE_DATA for an object replaced whose ETag
 * kii_get_etag() can't give: see there.
 */
kii_code_t kii_put_object(
		kii_t* kii,
		const kii_bucket_t* bucket,
		const char* object_id,
		const char* object_data,
		const char* object_content_type,
        const char* opt_etag);

/**
 * \brief Patch Kii object.
 * Key-Value pair included in patch_data is updated/ added.
 * Other existing Key-Value pair stored in the object are remain untouched.

 * \param [in,out] kii kii_t instance.
 * \param [in] bucket Specify the bucket to which the object is stored.
 * \param [in] object_id Specify the id of the object.
 * \param [in] patch_data Key-Value pairs of the object in JSON format.
 * \param [in] opt_etag If specified, If-Match header is sent to the endpoint.
 * If NULL or empty, If-Match header is not sent.
 * \return  kii_code_t. KII_ERR_TOO_LARGE_DATA for an object updated whose ETag
 * kii_get_etag() can't give: see there.
 */
kii_code_t kii_patch_object(
		kii_t* kii,
		const kii_bucket_t* bucket,
		const char* object_id,
		const char* patch_data,
		const char* opt_etag);

/**
 * \brief Delete Kii object.

 * \param [in,out] kii kii_t instance.
 * \param [in] bucket Specify the bucket to which the object is stored.
 * \param [in] object_id Specify the id of the object.
 * \return  kii_code_t
 */
kii_code_t kii_delete_object(
		kii_t* kii,
		const kii_bucket_t* bucket,
		const char* object_id);

/**
 * \brief Get Kii object.
 * When succeeded, object data is stored in the buffer given by kii_set_buff()
 * and its length can be determined by kii_get_resp_body_length().

 * \param [in,out] kii kii_t instance.
 * \param [in] bucket Specify the bucket to which the object is stored.
 * \param [in] object_id Specify the id of the object.
 * \return  kii_code_t. KII_ERR_TOO_LARGE_DATA, with the object in the buffer,
 * for an object whose ETag kii_get_etag() can't give: see there.
 */
kii_code_t kii_get_object(
		kii_t* kii,
		const kii_bucket_t* bucket,
		const char* object_id);

/**
 * \brief Upload object body.

 * \param [in,out] kii kii_t instance.
 * \param [in] bucket Specify the bucket to which the object is stored.
 * \param [in] object_id Specify the id of the object to which body is added.
 * \param [in] body_content_type Content-Type of the body.
 * \param [in] read_cb Callback reads body contents.
 * \param [in] userdata Context object pointer passed to read_cb.
 * \return kii_code_t
 */
kii_code_t kii_upload_object_body(
		kii_t* kii,
		const kii_bucket_t* bucket,
		const char* object_id,
		const char* body_content_type,
        const KII_CB_READ read_cb,
        void* userdata
);

/**
 * \brief Download object body.
 *
 * write_cb is given the object's body: that of a 2xx response alone. The body
 * of any other response, an error's, is read into kii's buffer, as for the
 * calls without a callback, cut short if the buffer has no room for it all:
 * kii_get_resp_body_length() bytes of the buffer set by kii_set_buff(). The
 * call then returns KII_ERR_RESP_STATUS. With a session,
 * a response refusing the token has it renewed and the request sent again,
 * write_cb not having been called.

 * \param [in,out] kii kii_t instance.
 * \param [in] bucket Specify the bucket to which the object is stored.
 * \param [in] object_id Specify the id of the object to which the body is stored.
 * \param [in] write_cb Callback writes body data. Required: without one, the
 * call returns KII_ERR_FAIL, nothing sent.
 * \param [in] userdata write_cb Context object passed to write_cb.
 * \return kii_code_t
 */
kii_code_t kii_download_object_body(
		kii_t* kii,
		const kii_bucket_t* bucket,
		const char* object_id,
        const KII_CB_WRITE write_cb,
        void* userdata);

/**
 * \brief Subscribe to the specified bucket.
 * After succeeded,
 * Events happened on the bucket will be notified by MQTT messages.

 * \param [in,out] kii kii_t instance.
 * \param [in] bucket Specify the bucket to subscribe.
 * \return kii_code_t
 */
kii_code_t kii_subscribe_bucket(
		kii_t* kii,
		const kii_bucket_t* bucket);

/**
 * \brief Unsubscribe from the specified bucket.

 * \param [in,out] kii kii_t instance.
 * \param [in] bucket Specify the bucket to subscribe.
 * \return kii_code_t
 */
kii_code_t kii_unsubscribe_bucket(
		kii_t* kii,
		const kii_bucket_t* bucket);

/**
 * \brief Subscribe to the specified topic.
 * After succeeded,
 * Messages sent to the topic will be notified by MQTT messages.

 * \param [in,out] kii kii_t instance.
 * \param [in] topic Specify the topic to subscribe.
 * \return kii_code_t
 */
kii_code_t kii_subscribe_topic(
		kii_t* kii,
		const kii_topic_t* topic);

/**
 * \brief Unsubscribe from the specified topic.

 * \param [in,out] kii kii_t instance.
 * \param [in] topic Specify the topic to unsubscribe.
 * \return kii_code_t
 */
kii_code_t kii_unsubscribe_topic(
		kii_t* kii,
		const kii_topic_t* topic);

/**
 * \brief Put topic.
 * \param [in,out] kii kii_t instance.
 * \param [in] topic Specify the topic to put.
 * \return kii_code_t
 */
kii_code_t kii_put_topic(
		kii_t* kii,
		const kii_topic_t* topic);

/**
 * \brief Delete topic.
 * \param [in,out] kii kii_t instance.
 * \param [in] topic Specify the topic to delete.
 * \return kii_code_t
 */
kii_code_t kii_delete_topic(
		kii_t* kii,
		const kii_topic_t* topic);

/**
 * \brief Send a push message to a topic.
 *
 * Kii Cloud sends the message to the installations of every thing and user
 * subscribed to the topic, the sender included. A thing's MQTT installation
 * receives it through the callback given to kii_start_push_task(). The message is sent
 * asynchronously: success means Kii Cloud accepted it, not that it has been
 * delivered.
 *
 * \param [in,out] kii kii_t instance.
 * \param [in] topic Specify the topic to send the message to. The author needs
 * permission to send messages to it.
 * \param [in] message The request body, a JSON object of type
 * application/vnd.kii.SendPushMessageRequest+json, sent as it is. "data" is
 * the message itself, a JSON object without nested objects or arrays, and at
 * least one push network has to be enabled. An MQTT installation receives a
 * message such as:
 * \code
 * {"data":{"key":"value"},"mqtt":{"enabled":true}}
 * \endcode
 * Kii Cloud's REST API reference describes the other fields.
 * \return kii_code_t. KII_ERR_TOO_LARGE_DATA if the message does not fit in
 * the buffer set by kii_set_buff(), and KII_ERR_RESP_STATUS if Kii Cloud
 * refuses it, as with 400 for a message it takes as invalid or 404 for a topic
 * that does not exist; kii_get_resp_status() gives the status.
 */
kii_code_t kii_send_push_message(
        kii_t* kii,
        const kii_topic_t* topic,
        const char* message);

/**
 * \brief Send a push message to a thing.
 *
 * Kii Cloud sends the message straight to the thing's MQTT installations,
 * without a topic; they receive it through the callback given to
 * kii_start_push_task(). Only MQTT delivers it. The message is sent
 * asynchronously: success means Kii Cloud accepted it, not that it has been
 * delivered.
 *
 * Kii Cloud accepts it from the thing itself, its owners and the app admin:
 * with a thing's own token, only that thing can be sent to.
 *
 * \param [in,out] kii kii_t instance.
 * \param [in] thing_id ID of the thing to send the message to.
 * \param [in] message The request body, as for kii_send_push_message(). "mqtt"
 * can be left out; disabling it is refused.
 * \return kii_code_t. KII_ERR_TOO_LARGE_DATA if the message does not fit in
 * the buffer set by kii_set_buff(), and KII_ERR_RESP_STATUS if Kii Cloud
 * refuses it; kii_get_resp_status() gives the status.
 */
kii_code_t kii_send_push_message_to_thing(
        kii_t* kii,
        const char* thing_id,
        const char* message);

/**
 * \brief Install push notification.
 *
 * The step is required to get the endpoint of MQTT before connecting to it.
 *
 * \param [in,out] kii kii_t instance.
 * \param [in] development Determines whether to use development or production environment.
 * \param [out] out_installation_id Installation ID is written to this argument.
 * Memory allocated for the struct and string buffer inside must be allocated/ freed by the application.
 * \return kii_code_t
 */
kii_code_t kii_install_push(
        kii_t* kii,
        bool development,
        kii_installation_id_t* out_installation_id);

/**
 * \brief Get MQTT endpoint.
 *
 * \param [in, out] kii kii_t instance.
 * \param [in] installation_id Installation ID obtained by kii_install_push().
 * \param [out] endpoint Endpoint information is written to the struct.
 * Memory allocated for the struct and string buffer inside must be allocated/ freed by the application.
 * \return kii_code_t
 */
kii_code_t kii_get_mqtt_endpoint(
        kii_t* kii,
        const char* installation_id,
        kii_mqtt_endpoint_t* endpoint);

/**
 * \brief Set the callback the MQTT task gives each message it receives.
 *
 * Required: kii_start_push_task() and kii_start_mqtt_task_with_endpoint()
 * start no task without one. Set it before starting the task.
 *
 * \param [out] kii kii_t instance.
 * \param [in] cb The callback.
 * \param [in] userdata Given to cb.
 */
void kii_set_cb_mqtt_message(kii_t* kii, KII_CB_MQTT_MESSAGE cb, void* userdata);

/**
 * \brief Start MQTT task and watch message arrival.
 *  After succeeded, asynchronous task is started and
 * the callback set by kii_set_cb_mqtt_message() is called when message is
 * delivered to the thing.
 * The task is created by task_create of the system set by kii_set_system().
 * If there is none, or it fails to create the task, no task is started and
 * KII_ERR_CREATE_TASK is returned.
 *
 * After kii_ti_onboard() returned an MQTT endpoint for the thing kii acts as,
 * the task connects with that endpoint, unless a task started by
 * kii_start_mqtt_task_with_endpoint() has replaced it since. Otherwise, when
 * kii's session renews its token by onboarding again and has the thing's
 * password, set by kii_session_set_password(), the task onboards again for the
 * endpoint, which renews the token too, and installs nothing itself. Failing
 * that, it installs push and fetches the endpoint from Kii Cloud's API. If the
 * broker refuses the credentials, it gets new ones the same way: by onboarding
 * again, or for the same installation.

 * \param [in,out] kii kii_t instance.
 * \param [in] keep_alive_interval_sec MQTT Keep-Alive interval in seconds.
 * MQTT keep alive interval in seconds. If 0, Keep Alive mechanism is disabled.
 * Otherwise, pingReq is sent to MQTT broker periodically with the specified interval.
 * Too short interval causes network congestion. We recommend to set this to few minutes.
 * At most 65535, the largest MQTT can carry. It is taken as a uint32_t
 * rather than a uint16_t so that a larger value is turned away here rather
 * than cut down to its low 16 bits where the function is called.
 * Unless 0, kmqtt has it longer than the receive timeout set by
 * kmqtt_set_socket(kmqtt_t*, ebisu_socket_t*, uint32_t), which then has to be
 * above 0, so at least 2: the task ends with KII_MQTT_ERR_CLIENT otherwise.
 * \return kii_code_t. KII_ERR_FAIL, with no task started, if
 * keep_alive_interval_sec is larger than 65535, if the message callback, the
 * system's delay_ms, the MQTT client or an operation of it, the HTTP client
 * or the buffer it needs is not set, or if the task of an earlier start is
 * still running. What the MQTT client needs of its own, kmqtt's socket and
 * buffer, the client checks as the task connects. That task runs
 * until the callback set by kii_set_cb_task_continue() ends it, or an error
 * does, and has finished by the time the callback set by kii_set_cb_task_exit()
 * is called, which may start it again. A task ended any other way, such as by
 * killing its thread, needs kii_init() before starting again.
 * KII_ERR_CREATE_TASK if no system with a task_create is set by
 * kii_set_system(), or it fails.
 */
kii_code_t kii_start_push_task(
		kii_t* kii,
        uint32_t keep_alive_interval_sec);

/**
 * \brief Start the MQTT task with an endpoint of the application's.
 *
 * As kii_start_push_task(), but for a broker the application has the
 * credentials of, obtained some other way: the task connects with a copy of
 * endpoint, rather than installing push or using what onboarding returned,
 * and subscribes to its topic. The copy replaces the endpoint onboarding
 * returned, so a task kii_start_push_task() starts later installs push and
 * fetches its endpoint again. Neither the HTTP socket nor the buffer set by
 * kii_set_buff() is needed.
 *
 * When the broker refuses the credentials, the task asks the callback set by
 * kii_set_cb_mqtt_credentials() for new ones. Without one, or if it gives
 * none, the task ends, with KII_MQTT_ERR_CREDENTIALS. When it can't reach the
 * broker, it goes on trying, with the waits kii_set_mqtt_retry_wait_max()
 * bounds.
 *
 * \param [in, out] kii kii_t instance.
 * \param [in] endpoint The broker, the credentials and the topic: host,
 * port_ssl, or port_tcp with kii_enable_insecure_mqtt(), username, password
 * and topic. The client identifier is the topic unless
 * kii_set_mqtt_client_id() sets another. Copied.
 * \param [in] keep_alive_interval_sec As for kii_start_push_task().
 * \return kii_code_t. KII_ERR_TOO_LARGE_DATA if a string of endpoint isn't
 * terminated within its array, KII_ERR_FAIL if its host or topic is empty, or
 * as kii_start_push_task() for the rest, all with no task started.
 */
kii_code_t kii_start_mqtt_task_with_endpoint(
        kii_t* kii,
        const kii_mqtt_endpoint_t* endpoint,
        uint32_t keep_alive_interval_sec);

/**
 * \brief Set the client identifier CONNECT carries.
 *
 * The endpoint's topic by default, as Kii Cloud's broker takes it. Another
 * broker may want another. Set it before starting the task.
 *
 * \param [out] kii kii_t instance.
 * \param [in] client_id The identifier, terminated, kept as a pointer, so it
 * has to outlive the task, or NULL for the topic.
 * \return KII_ERR_TOO_LARGE_DATA, changing nothing, for one longer than
 * 65535 bytes, which CONNECT can't carry.
 */
kii_code_t kii_set_mqtt_client_id(kii_t* kii, const char* client_id);

/**
 * \brief Set the callback asked for new credentials when the broker refuses
 * those of a task started with kii_start_mqtt_task_with_endpoint().
 *
 * A task started with kii_start_push_task() gets new ones from Kii Cloud
 * instead, and doesn't call it. Set it before starting the task.
 *
 * \param [out] kii kii_t instance.
 * \param [in] cb The callback, or NULL for none.
 * \param [in] userdata Given to cb.
 */
void kii_set_cb_mqtt_credentials(kii_t* kii, KII_CB_MQTT_CREDENTIALS cb, void* userdata);

/**
 * \brief Publish a message through the MQTT task, and wait until it is done.
 *
 * The task sends it on its connection, as the socket can't be used by two
 * tasks at once. It does so once it is connected and subscribed, between
 * receives. The task asks the MQTT client to wait KII_MQTT_RECV_WAIT_TURN_MS
 * at a time, 100 milliseconds unless defined otherwise, and sends the message
 * at the end of the turn. kmqtt waits so with a socket that has recv_wait.
 * Without one, it waits until the receive under way returns, which with
 * nothing arriving is when the receive timeout set by kmqtt_set_socket()
 * runs out, and the turn more, so a shorter timeout has the message sent
 * sooner. While the task can't reach the broker,
 * the message waits.
 *
 * At QoS 0, it is done once sent. At QoS 1, once the broker acknowledges it
 * with PUBACK: if the connection is lost before, the task sends it again on the
 * next, with DUP, so the broker may get it twice. Whether the broker takes it,
 * and who receives it, is the broker's: one may acknowledge a message it drops,
 * or close the connection. The same with MQTT 3.1 and 3.1.1.
 *
 * The task has one message at a time. A call made while another's message is
 * not yet done waits for it first, within its own timeout_ms. A message at
 * QoS 1 whose call timed out before its PUBACK came is done with: the next
 * message doesn't wait for that PUBACK, which the task takes, and logs, if it
 * comes later on the same connection.
 *
 * Not to be called from the task, such as from its callbacks: it would wait for
 * the task, which waits for the callback to return, until timeout_ms ran out.
 *
 * \param [in,out] kii kii_t instance, whose task was started with
 * kii_start_push_task() or kii_start_mqtt_task_with_endpoint().
 * \param [in] topic The topic, terminated: in UTF-8, not empty, without
 * wildcards, and at most 65535 bytes. Read until the function returns.
 * \param [in] payload The payload, payload_length bytes of any value. Read until
 * the function returns. NULL if payload_length is 0.
 * \param [in] payload_length The payload's length in bytes.
 * \param [in] qos The quality of service.
 * \param [in] retain Whether the broker is to keep it as the topic's retained
 * message, which it sends whoever subscribes later.
 * \param [in] timeout_ms How long to wait, in milliseconds, by the monotonic_ms of
 * the system set by kii_set_system(), or by adding up the function's waits
 * without one. A send under way when it runs out is waited for, as it reads
 * topic and payload: that takes at most the socket's send timeout more.
 * \return kii_code_t. KII_ERR_OK once the message is done.
 * KII_ERR_TIMEOUT if it isn't by timeout_ms: the task drops it, though one at
 * QoS 1 sent before may have reached the broker, as what didn't come was its
 * acknowledgement. KII_ERR_SOCK_SEND if sending one at QoS 0 failed: the broker
 * may have got it or not, and it isn't sent again. KII_ERR_FAIL if no lock is set
 * by kii_set_mqtt_lock(), or no system, if the task isn't running, or ends
 * before the message is done, and, without sending anything, for a topic MQTT
 * doesn't allow, a NULL payload of some length, or a qos that isn't one.
 * KII_ERR_TOO_LARGE_DATA, sending nothing, for a topic longer than 65535 bytes,
 * or a message longer than a PUBLISH can carry.
 */
kii_code_t kii_mqtt_publish(
        kii_t* kii,
        const char* topic,
        const char* payload,
        size_t payload_length,
        kii_mqtt_qos_t qos,
        bool retain,
        uint32_t timeout_ms);

/**
 * \brief Set the lock kii_mqtt_publish() shares with the MQTT task.
 *
 * Needed by kii_mqtt_publish(). It is held only to look at or change the
 * message the two share, never during a socket operation or a wait, and need
 * not be recursive. Set it before starting the task.
 *
 * \param [out] kii kii_t instance.
 * \param [in] lock The lock. It has to outlive the task, and any call of
 * kii_mqtt_publish().
 */
void kii_set_mqtt_lock(kii_t* kii, ebisu_lock_t* lock);

/**
 * \brief Set the lock the push task holds for each HTTP request of its own.
 *
 * The push task makes requests with the kii_t's HTTP socket, buffer and
 * response: to install push and get the MQTT endpoint when it starts, and
 * again when the broker refuses its credentials or can't be reached. An
 * application that calls an API on the same kii_t from another task while the
 * push task runs would have the two write one buffer. With this lock set, the
 * task holds it from each such request until it has read the response, and
 * the application holds it likewise, with ebisu_lock_acquire() and
 * ebisu_lock_release(), around each API it calls on the kii_t and what it
 * reads of the response after.
 *
 * Unset, as it is by default, the task takes no lock, and the application
 * keeps its calls from the task's another way: a kii_t of its own, sharing
 * the session.
 *
 * It is not held during the task's waits, nor by the task while it receives.
 * It need not be recursive: don't call an API on the kii_t holding it from the
 * task's callbacks, which the task may call holding it. Set it before starting
 * the task.
 *
 * \param [out] kii kii_t instance.
 * \param [in] lock The lock, or NULL for none. It has to outlive the task.
 */
void kii_set_http_lock(kii_t* kii, ebisu_lock_t* lock);

/**
 * \brief Execute a specific version of server code.
 *
 * \param [in,out] kii kii_t instance.
 * \param [in] version Version identifier to be used during execution.
 * \param [in] endpoint_name Name of the endpoint to be executed.
 * \param [in] params Parameters given to endpoint. Expect JSON object.
 * \return KII_ERR_OK for a 2xx response, KII_ERR_RESP_STATUS for another,
 * or what kept the request from being made. The response's body is left in
 * the buffer set by kii_set_buff(), kii_get_resp_body_length() bytes long,
 * for kii_get_server_code_result() to read.
 */
kii_code_t kii_execute_server_code_version(
        kii_t* kii,
        const char* version,
        const char* endpoint_name,
        const char* params);

/**
 * \brief Execute current version of server code.
 *
 * \param [in,out] kii kii_t instance.
 * \param [in] endpoint_name Name of the endpoint to be executed.
 * \param [in] params Parameters given to endpoint. Expect JSON object.
 * \return As kii_execute_server_code_version().
 */
kii_code_t kii_execute_server_code(
		kii_t* kii,
		const char* endpoint_name,
		const char* params);

/**
 * \brief Execute server code with a token other than the thing's, or none.
 *
 * kii_execute_server_code() and kii_execute_server_code_version() send the
 * token of the thing kii acts as. This sends the one given: an application
 * administrator's, a user's or another thing's, or none, for an endpoint that
 * runs without one. A session never renews or replaces it.
 *
 * \param [in,out] kii kii_t instance.
 * \param [in] version Version identifier to be used during execution, or NULL
 * for the current one.
 * \param [in] endpoint_name Name of the endpoint to be executed.
 * \param [in] params Parameters given to endpoint. Expect JSON object.
 * \param [in] access_token Token sent as a bearer token, or NULL to send none.
 * \return As kii_execute_server_code_version().
 */
kii_code_t kii_execute_server_code_with_token(
        kii_t* kii,
        const char* version,
        const char* endpoint_name,
        const char* params,
        const char* access_token);

/**
 * \brief Execute server code with the application's credentials.
 *
 * Instead of a token, the request carries the application's own credentials,
 * as Basic authorization of the application's ID, as thing-interaction
 * onboarding sends them: for an endpoint that takes them. A session never
 * renews or replaces anything for it.
 *
 * \param [in,out] kii kii_t instance.
 * \param [in] version Version identifier to be used during execution, or NULL
 * for the current one.
 * \param [in] endpoint_name Name of the endpoint to be executed.
 * \param [in] params Parameters given to endpoint. Expect JSON object.
 * \return As kii_execute_server_code_version().
 */
kii_code_t kii_execute_server_code_with_app_auth(
        kii_t* kii,
        const char* version,
        const char* endpoint_name,
        const char* params);

/**
 * \brief A server code's response, as kii_get_server_code_result() reads it.
 *
 * Its pointers are into the buffer set by kii_set_buff(), so it is good until
 * the next request. A member that isn't there has jkii_member_t#value NULL
 * and jkii_member_t#type JKII_FIELD_TYPE_ANY, which the jkii_member_ readers
 * refuse as a type mismatch.
 */
typedef struct kii_server_code_result_t {
    /** \brief The response's status, as kii_get_resp_status() gives it, or 0
     * if there was none. */
    uint16_t status;
    /** \brief The body, as it came, whatever it is, or NULL if kii has no
     * buffer. */
    const char* body;
    /** \brief Its length, as kii_get_resp_body_length() gives it. */
    size_t body_length;
    /** \brief With KII_ERR_OK, the value of the body's returnedValue,
     * whatever the endpoint returned: an object, an array, a string, a
     * number, true, false or null, as jkii_find_member() gives it. */
    jkii_member_t returned_value;
    /** \brief With KII_ERR_RESP_STATUS, for an error of Kii's own, its
     * errorCode, a string, as ENDPOINT_INVOCATION_ERROR or
     * SERVER_CODE_VERSION_NOT_FOUND, which jkii_member_string() copies. */
    jkii_member_t error_code;
    /** \brief With error_code, the error's message, if it is a string. */
    jkii_member_t message;
    /** \brief With error_code, the error's details, of any type, if there are
     * any: for ENDPOINT_INVOCATION_ERROR, an object with errorCode and message
     * of its own, as RUNTIME_ERROR or EXECUTION_TIMEOUT and what the code
     * threw, which jkii_find_member() reads. */
    jkii_member_t details;
    /** \brief The steps the code took, from the X-Step-Count header, or -1
     * without one that is a count. */
    int64_t step_count;
    /** \brief The version of the environment the code ran in, from the
     * X-Environment-Version header, or -1 without one that is a number. */
    int64_t environment_version;
} kii_server_code_result_t;

/**
 * \brief Read the response of the server code just executed.
 *
 * Call it after kii_execute_server_code(), kii_execute_server_code_version(),
 * kii_execute_server_code_with_token() or
 * kii_execute_server_code_with_app_auth(), and before the next request.
 *
 * A 2xx response wraps what the endpoint returned as
 * `{"returnedValue": ...}`. An error of Kii's own comes with a Content-Type of
 * `application/vnd.kii.<name>+json`, as
 * `application/vnd.kii.EndpointInvocationErrorException+json`, and a body
 * with errorCode, message and, for some errors, details. An error without
 * that Content-Type, such as one from a proxy on the way, is left to the
 * caller, in kii_server_code_result_t#body, as is a 2xx body that isn't
 * wrapped.
 *
 * Nothing of the body is logged: an error refusing credentials may hold them.
 *
 * \param [in] kii kii_t instance.
 * \param [out] out_result What the response holds: its status, body and
 * headers always, and the rest as the return value says.
 * \return KII_ERR_OK for a 2xx response that wraps a value, with
 * kii_server_code_result_t#returned_value; KII_ERR_PARSE_JSON for a 2xx
 * response that doesn't; KII_ERR_RESP_STATUS for any other status, with
 * kii_server_code_result_t#error_code, message and details for an error of
 * Kii's own; or KII_ERR_FAIL if no response was read.
 */
kii_code_t kii_get_server_code_result(
        kii_t* kii,
        kii_server_code_result_t* out_result);

/**
 * \brief Execute onboarding.

 * Note: input params other than vendor_thing_id and password are ignored after the first registration.
 *
 * Where MQTT is enabled, onboarding also installs push and returns the MQTT
 * endpoint, which is kept: kii_start_push_task() then connects with it, rather
 * than installing push and fetching the endpoint from Kii Cloud.
 * \param [in, out] kii kii_t instance.
 * \param [in] vendor_thing_id Unique ID determined by device vendor.
 * \param [in] password Password of the device.
 * \param [in] thing_type Type of the device.
 * \param [in] firmware_version Firmware version of the device.
 * \param [in] layout_position You'll set NULL and STAND_ALONE is chosen. Other position won't be used.
 * \param [in] thing_properties Properties of thing. Expect JSON object include custom properties defined by Vendor.
 * Can be NULL if you don't need them.
 * \return kii_code_t
 */
kii_code_t kii_ti_onboard(
        kii_t* kii,
        const char* vendor_thing_id,
        const char* password,
        const char* thing_type,
        const char* firmware_version,
        const char* layout_position,
        const char* thing_properties);

/**
 * \brief Put firmware version.
 *
 * \param [in, out] kii kii_t instance.
 * \param [in] firmware_version Firmware version string.
 * \return kii_code_t
 */
kii_code_t kii_ti_put_firmware_version(
        kii_t* kii,
        const char* firmware_version);

/**
 * \brief Stores firmware version.
 */
typedef struct kii_ti_firmware_version_t {
    char firmware_version[KII_FIRMWARE_VERSION_MAX_SIZE]; /**< \brief Firmware version string. */
} kii_ti_firmware_version_t;

/**
 * \brief Get current firmware version from the cloud.
 *
 * \param [in, out] kii kii_t instance.
 * \param [out] version Firmware version is written to the struct.
 * \return kii_code_t
 */
kii_code_t kii_ti_get_firmware_version(
        kii_t* kii,
        kii_ti_firmware_version_t* version);

/**
 * \brief Put thing state.
 *
 * \param [in, out] kii kii_t instance.
 * \param [in] state_read_cb Callback reads state.
 * \param [in] state_read_cb_data Context object passed to state_read_cb.
 * \param [in] opt_content_type Content-Type can be specified when you use data normalizer.
 * If you don't use data normalizer, set NULL.
 * \param [in] opt_content_encoding Content-Encoding can be specified when you use data normalizer.
 * If you don't use data normalizer, set NULL. Please note that sdk doesn't encode the state.
 * We expect app encodes state beforehand and encoded state is read from KII_CB_READ callback.
 * \param [in] opt_normalizer_host Specify data normalizer host.
 * If you don't use data normalizer, set NULL.
 * \return kii_code_t
 */
kii_code_t kii_ti_put_state(
        kii_t* kii,
        KII_CB_READ state_read_cb,
        void* state_read_cb_data,
        const char* opt_content_type,
        const char* opt_content_encoding,
        const char* opt_normalizer_host);

/**
 * \brief Put thing state in bulk.
 *
 * \param [in, out] kii kii_t instance.
 * \param [in] state_read_cb Callback reads state.
 * \param [in] state_read_cb_data Context object passed to state_read_cb.
 * \param [in] opt_content_type Content-Type can be specified when you use data normalizer.
 * If you don't use data normalizer, set NULL.
 * \param [in] opt_content_encoding Content-Encoding can be specified when you use data normalizer.
 * If you don't use data normalizer, set NULL. Please note that sdk doesn't encode the state.
 * We expect app encodes state beforehand and encoded state is read from KII_CB_READ callback.
 * \param [in] opt_normalizer_host Specify data normalizer host.
 * If you don't use data normalizer, set NULL.
 * \return kii_code_t
 */
kii_code_t kii_ti_put_bulk_states(
        kii_t* kii,
        KII_CB_READ state_read_cb,
        void* state_read_cb_data,
        const char* opt_content_type,
        const char* opt_content_encoding,
        const char* opt_normalizer_host);

/**
 * \brief Patch thing state.
 *
 * \param [in, out] kii kii_t instance.
 * \param [in] state_read_cb Callback reads state.
 * \param [in] state_read_cb_data Context object passed to state_read_cb.
 * \param [in] opt_content_type Content-Type can be specified when you use data normalizer.
 * If you don't use data normalizer, set NULL.
 * \param [in] opt_content_encoding Content-Encoding can be specified when you use data normalizer.
 * If you don't use data normalizer, set NULL. Please note that sdk doesn't encode the state.
 * We expect app encodes state beforehand and encoded state is read from KII_CB_READ callback.
 * \param [in] opt_normalizer_host Specify data normalizer host.
 * If you don't use data normalizer, set NULL.
 * \return kii_code_t
 */
kii_code_t kii_ti_patch_state(
        kii_t* kii,
        KII_CB_READ state_read_cb,
        void* state_read_cb_data,
        const char* opt_content_type,
        const char* opt_content_encoding,
        const char* opt_normalizer_host);

/**
 * \brief Patch thing state in bulk.
 *
 * \param [in, out] kii kii_t instance.
 * \param [in] state_read_cb Callback reads state.
 * \param [in] state_read_cb_data Context object passed to state_read_cb.
 * \param [in] opt_content_type Content-Type can be specified when you use data normalizer.
 * If you don't use data normalizer, set NULL.
 * \param [in] opt_content_encoding Content-Encoding can be specified when you use data normalizer.
 * If you don't use data normalizer, set NULL. Please note that sdk doesn't encode the state.
 * We expect app encodes state beforehand and encoded state is read from KII_CB_READ callback.
 * \param [in] opt_normalizer_host Specify data normalizer host.
 * If you don't use data normalizer, set NULL.
 * \return kii_code_t
 */
kii_code_t kii_ti_patch_bulk_states(
        kii_t* kii,
        KII_CB_READ state_read_cb,
        void* state_read_cb_data,
        const char* opt_content_type,
        const char* opt_content_encoding,
        const char* opt_normalizer_host);

/**
 * \brief Start making REST API call.
 *
 * Between this function and kii_api_call_run(kii_t*), you can call
 * kii_api_call_append_body(kii_t*, const char* size_t) and
 * kii_api_call_append_header(kii_t*, const char*, const char*) any
 * number of times.
 *
 * \param [in, out] kii kii_t instance.
 * \param [in] http_method Method of the http request.
 * \param [in] resource_path Resource path of http request.
 * \param [in] content_type Content-Type of request body.
 * \param [in] set_authentication_header A flag determines whether to send authentication header.
 * \return kii_code_t. KII_ERR_TOO_LARGE_DATA for a method of
 * KII_METHOD_MAX_SIZE bytes or more, or a path of KII_PATH_MAX_SIZE, and
 * KII_ERR_FAIL for one with a space or a control character in it, which
 * would break the request line: what a path can't have as it is, the caller
 * percent-encodes.
 */
kii_code_t kii_api_call_start(
        kii_t* kii,
        const char* http_method,
        const char* resource_path,
        const char* content_type,
        bool set_authentication_header);

/**
 * \brief Append request body.
 *
 * This function must be called between kii_api_call_start(kii_t*,
 * const char*, const char*, const char*, bool) and
 * kii_api_call_run(kii_t*).
 *
 * \param [in] kii kii_t instance.
 * \param [in] chunk Part of the body to be appended.
 * \param [in] chunk_size Size of the chunk.
 * \return kii_code_t.
 */
kii_code_t kii_api_call_append_body(
        kii_t* kii,
        const char* chunk,
        size_t chunk_size);

/**
 * \brief Have the request body read through a callback as it is sent.
 *
 * In place of kii_api_call_append_body(), between kii_api_call_start() and
 * kii_api_call_run(): the body never has to be held whole, so it can be
 * longer than the buffer set by kii_set_buff(), which then holds only the
 * response. read_cb is called until it returns 0, as for
 * kii_upload_object_body(), with at most the stream buffer's size each time.
 *
 * With a length, the body goes with a Content-Length, and read_cb has to give
 * exactly that much: more, or 0 sooner, fails the call with KII_ERR_FAIL, as
 * the server would wait for the rest. With KHC_REQ_BODY_LENGTH_UNKNOWN it goes
 * chunked, which some intermediaries handle poorly.
 *
 * With a session, a request the server refuses for its token isn't sent
 * again, as its body has been read once: kii_api_call_run() gives the 403, and
 * the next request goes with the renewed token.
 *
 * \param [in, out] kii kii_t instance.
 * \param [in] read_cb Reads the body.
 * \param [in] userdata Given to read_cb.
 * \param [in] length The body's length, or KHC_REQ_BODY_LENGTH_UNKNOWN.
 * \return KII_ERR_FAIL if read_cb is NULL or kii_api_call_append_body() has
 * appended to the body already.
 */
kii_code_t kii_api_call_set_body_reader(
        kii_t* kii,
        KII_CB_READ read_cb,
        void* userdata,
        size_t length);

/**
 * \brief Append request header.
 *
 * This function must be called between kii_api_call_start(kii_t*,
 * const char*, const char*, const char*, bool) and
 * kii_api_call_run(kii_t*).
 *
 * \param [in] kii kii_t instance.
 * \param [in] key Key of http header.
 * \param [in] value Value of http header.
 * \return kii_code_t. KII_ERR_TOO_LARGE_DATA if the header doesn't fit in what
 * the request's other headers leave of the buffer set by
 * kii_set_req_header_buff(), or of the one kii allocates without it, which
 * KII_ERR_ALLOCATION says it couldn't. KII_ERR_FAIL if the key or the value has
 * a CR or an LF in it, which would make it two headers. On any error the
 * request's headers are cleared, and it has to be started again.
 */
kii_code_t
kii_api_call_append_header(
        kii_t* kii,
        const char* key,
        const char* value);

/**
 * \brief Send request and retrieve response.
 * Assume HTTP request is built by following APIs:
 *
 * - kii_api_call_start(kii_t*, const char*,const char*, const char*, bool)
 * - kii_api_call_append_body(kii_t*, const char*, size_t)
 * - kii_api_call_append_header(kii_t*, const char*, const char*)
 *
 * Response status can be obtained by kii_get_resp_status(kii_t*)
 * Response body is written to the buffer set by kii_set_buff() and
 * its size can be determined by kii_get_resp_body_length()
 *
 * \param [in] kii SDK object.
 * \return kii_code_t.
 */
kii_code_t kii_api_call_run(kii_t* kii);

/**
 * \brief Set buffer used to construct/ parse HTTP request/ response.

 * This method must be called and set valid buffer before calling method initiate HTTP session
 * such as kii_auth_thing(), kii_post_object(), etc.
 * The buffer is used to serialize/ deserialize JSON.

 * When handling request body which could be large in following APIs,
 * - kii_upload_object_body(),
 * - kii_ti_put_state()
 * The buffer is not used. Stream based KII_CB_READ is used instead.
 * You don't have to take account the buffer size used by those request.

 * Similary when handling response body which could be large in following APIs,
 * kii_download_object_body()
 * The buffer is not used. Stream based KII_CB_WRITE is used instead.
 * You don't have to take account the buffer size used by those response.

 * You can change the size of buffer depending on the request/ response size.
 * It must be enough large to store whole request/ response except for method listed above:
 * a response's body can be at most one byte shorter than the buffer, and a
 * longer one fails the call as KII_ERR_TOO_LARGE_DATA. The body in it is
 * kii_get_resp_body_length() bytes, and is not a string: read it by that length.
 * Typically, 4096 bytes is enough. However it varies depending on your data schema used to define
 * object or thing. If object becomes large, consider putting them in object body.

 * \param [out] kii kii_t instance.
 * \param [in] buff Pointer to the buffer.
 * \param [in] buff_size Size of the buffer.
 */
void kii_set_buff(kii_t* kii, char* buff, size_t buff_size);



/**
 * \brief Set the HTTP client requests are sent through.
 *
 * An ebisu_http_t, as ebisu_http.h describes: khc's, the base of a khc_t set
 * up with khc_init(khc_t*) and given its socket with khc_set_socket(khc_t*,
 * ebisu_socket_t*), or another. kii gives it each request whole, so what is
 * the client's own, such as khc's socket, buffers, system and logger, is set
 * on it. Without one, every request fails with KII_ERR_FAIL, sending
 * nothing.
 *
 * \param [out] kii kii_t instance.
 * \param [in] http The client, or NULL for none. It has to outlive kii, or
 * be replaced first.
 */
void kii_set_http(kii_t* kii, ebisu_http_t* http);

/**
 * \brief Set the quality of service the push task subscribes with.
 *
 * QoS 0 by default. With QoS 1, a message the sender asks to be sent at QoS 1
 * is sent until the task acknowledges it, which with kmqtt the task does once
 * the push callback has returned, so a message sent as the connection is lost
 * arrives after the task reconnects, and may arrive twice. An MQTT client that
 * acknowledges it before, as libmosquitto's does, loses one lost while the
 * callback has it. Kii Cloud sends a push
 * message at QoS 1 when its "mqtt" object has "qos": 1. A message is sent at
 * the lower of the two. Set it before starting the task.
 *
 * A message too large for the MQTT client's room, kmqtt's buffer, is still
 * dropped, and at QoS 1 acknowledged all the same, as it would never fit.
 *
 * \param [out] kii kii_t instance.
 * \param [in] qos The quality of service.
 */
void kii_set_mqtt_qos(kii_t* kii, kii_mqtt_qos_t qos);

/**
 * \brief Set the last will CONNECT carries.
 *
 * The broker publishes it if the task's connection is lost, rather than ended
 * with DISCONNECT, which the task sends when it stops: other clients can tell
 * that the device went away. Each CONNECT carries it, and the buffer set by
 * kmqtt_set_buff(kmqtt_t*, char*, size_t) has to hold it too, its topic and message. Set it before
 * starting the task.
 *
 * \param [out] kii kii_t instance.
 * \param [in] will The will, which is kept as a pointer, so it and what it
 * points to have to outlive the task, or NULL for none, the default.
 * \return KII_ERR_TOO_LARGE_DATA for a topic or message longer than 65535
 * bytes, KII_ERR_FAIL for one without a topic, with a topic a message can't
 * be published on, as ebisu_mqtt_is_topic_name() says, with a NULL message of
 * some length, or with a QoS that isn't one; changing nothing.
 */
kii_code_t kii_set_mqtt_will(kii_t* kii, const kii_mqtt_will_t* will);

/**
 * \brief Set whether the push task asks for a clean session.
 *
 * true by default: the broker forgets the task's session, its
 * subscription included, when the connection ends. With false, it keeps
 * the session, and with QoS 1 set by kii_set_mqtt_qos() the messages sent at
 * QoS 1 while the task is away, and sends them when it connects again: while
 * it reconnects, or after it is stopped and started again. The session is the
 * thing's, kept under its topic. Set it before starting the task.
 *
 * \param [out] kii kii_t instance.
 * \param [in] clean_session false to have the broker keep the session.
 */
void kii_set_mqtt_clean_session(kii_t* kii, bool clean_session);

/**
 * \brief Set the MQTT client the push task drives.
 *
 * An ebisu_mqtt_t, as ebisu_mqtt.h describes: kmqtt's, the base of a kmqtt_t
 * set up with kmqtt_init(kmqtt_t*) and given its socket and buffer with
 * kmqtt_set_socket(kmqtt_t*, ebisu_socket_t*, uint32_t) and
 * kmqtt_set_buff(kmqtt_t*, char*, size_t), or another. The task connects,
 * subscribes, publishes and waits with it from its own task, so what is the
 * client's own, such as kmqtt's socket, buffer, system and logger, is set on
 * it.
 *
 * With a lock set by kii_set_mqtt_lock(), for kii_mqtt_publish(), the task
 * asks the client to wait KII_MQTT_RECV_WAIT_TURN_MS at a time, and sends a
 * message given meanwhile at the end of the turn. kmqtt waits so with a
 * socket that has recv_wait, and as long as a receive does without one.
 *
 * \param [out] kii kii_t instance.
 * \param [in] mqtt The client, or NULL for none. It has to outlive the task.
 */
void kii_set_mqtt(kii_t* kii, ebisu_mqtt_t* mqtt);

/**
 * \brief Set the longest wait between the push task's attempts to reach the
 * cloud.
 *
 * When an attempt fails, to install push, to get the endpoint, or to connect
 * to the broker and subscribe, the task waits before the next. The wait starts
 * at 2 seconds and doubles with each failure in a row, up to this, and what
 * the task waits is half to all of it, a share that depends on the thing, so
 * that devices that lost the cloud together don't come back together. A
 * connection that stays subscribed for 30 seconds starts it over; one lost
 * sooner is one more failure, so that a broker that closes connections as
 * soon as they are made isn't reconnected to every few seconds.
 *
 * A shorter one brings a device back sooner after an outage, and has more
 * devices try during it. Set it before starting the task.
 *
 * \param [out] kii kii_t instance.
 * \param [in] max_sec The longest wait, in seconds: 300, five minutes, unless
 * this sets another. From 1 to 4294967, the most milliseconds a uint32_t holds.
 * \return KII_ERR_FAIL, changing nothing, if max_sec is out of that range.
 */
kii_code_t kii_set_mqtt_retry_wait_max(kii_t* kii, uint32_t max_sec);
/**
 * \brief Set the system: tasks, delays and a monotonic clock.
 *
 * The MQTT task is created with its task_create, and waits with its delay_ms.
 * If it has a monotonic_ms, the task times how long a connection has stayed
 * subscribed by it, for the waits between attempts. Otherwise it estimates the
 * time by adding up the waits it asks the MQTT client for.
 *
 * Requests and the MQTT connection don't: the HTTP client set by
 * kii_set_http() and the MQTT client set by kii_set_mqtt() have their own, as
 * khc_set_system(khc_t*, ebisu_system_t*) and
 * kmqtt_set_system(kmqtt_t*, ebisu_system_t*) set khc's and kmqtt's, by which
 * kmqtt times the keep-alive.
 *
 * \param [out] kii kii_t instance.
 * \param [in] system The system. It has to outlive kii.
 */
void kii_set_system(kii_t* kii, ebisu_system_t* system);

/**
 * \brief Set how long a request may take.
 *
 * From connecting to the end of the response, so that a server that answers a
 * byte at a time, each within the socket's receive timeout, can't hold the
 * request for ever. Once it has passed, the request is KII_ERR_TIMEOUT. khc
 * waits for the response no longer than it, on a socket with recv_wait, as
 * platform's ports have; a socket operation that blocks otherwise runs to its
 * own timeout first. A request that renews the session's token, and the request
 * sent again after it, are timed each on its own. It applies to the push task's
 * requests too, which try again after a timeout.
 *
 * The HTTP client set by kii_set_http() times it, each request carrying it.
 * khc does so by the monotonic_ms of the system set by khc_set_system(khc_t*,
 * ebisu_system_t*): without one, a request fails with KII_ERR_FAIL, sending
 * nothing.
 *
 * \param [out] kii kii_t instance.
 * \param [in] timeout_sec The longest a request may take, in seconds, or 0,
 * the default, for no limit. At most 4294967, the most milliseconds a uint32_t
 * holds.
 * \return KII_ERR_FAIL, changing nothing, for a longer one.
 */
kii_code_t kii_set_request_timeout(kii_t* kii, uint32_t timeout_sec);

/**
 * \brief set callback determines whether to continue or discontinue task.

 * If this method is not called or NULL is set, task exits only when un-recoverble error occurs.
 * If you need cancellation mechanism, you need to set this callback.
 * Terminate task without using this callback may cause memory leak.
 * This method must be called before calling kii_start_push_task().

 * In case checking cancellation flag in continue_cb, the flag might be set by other task/ thread.
 * Implementation must ensure consistency of the flag by using Mutex, etc.

 * If un-recoverble error occurs, task exits the infinite loop and immediately calls KII_CB_TASK_EXIT callback if set.
 * In this case KII_CB_TASK_CONTINUE callback is not called.

 * \param [out] kii kii_t instance
 * \param [in] cb_continue Callback determines whether to continue or discontinue task.
 * If cb_continue returns true, task continues. Otherwise the task exits the infinite loop
 * and calls KII_CB_TASK_EXIT callback if set.
 * task_info argument type of the continue_cb function (defined as void* in KII_CB_TASK_EXIT) is kii_mqtt_task_info_t*.
 * \param [in] userdata Context data pointer passed as second argument when cb_continue is called.
 */
void kii_set_cb_task_continue(kii_t* kii, KII_CB_TASK_CONTINUE cb_continue, void* userdata);

/**
 * \brief Callback called right before exit of MQTT task.

 * Task exits when the task is discontinued by KII_CB_TASK_CONTINUE callback or
 * un-recoverble error occurs.
 * If it has a connection to the MQTT broker open, it ends it first with the
 * MQTT client's disconnect, so exit_cb is called with no MQTT connection
 * open: on a connection the broker accepted, kmqtt sends DISCONNECT before
 * closing it.
 * In exit_cb, you'll need to free the MQTT client set by kii_set_mqtt(), with
 * what it holds, such as kmqtt's socket and buffer, and the userdata passed to
 * kii_set_cb_task_continue() and kii_set_cb_task_exit(), in case not yet freed.

 * In addition, you may need to call task/ thread termination API.
 * It depends on the task/ threading framework you used to create task/ thread.
 * After the exit_cb returned, task function immediately returns.

 * If this API is not called or set NULL,
 * task function immediately returns when task is discontinued or un-recoverble error occurs.

 * \param [out] kii kii_t instance
 * \param [in] cb_exit Called right before the exit.
 * task_info argument type of cb_exit (defined as void* in KII_CB_TASK_EXIT) is kii_mqtt_task_info_t*.
 * \param [in] userdata Context data pointer passed as second argument when cb_exit is called.
 */
void kii_set_cb_task_exit(kii_t* kii, KII_CB_TASK_EXIT cb_exit, void* userdata);

/**
 * \brief Set the callback the MQTT task tells why it reconnects, waits or
 * drops a message.
 *
 * The continue callback sees the task's state, and the exit callback the
 * error that ended it. This tells the rest: a failed request, CONNACK's and
 * SUBACK's codes, which send or receive failed, an unanswered PINGREQ, a
 * message dropped. Optional. Set it before starting the task.
 *
 * \param [out] kii kii_t instance.
 * \param [in] cb The callback, or NULL for none.
 * \param [in] userdata Given to cb.
 */
void kii_set_cb_mqtt_event(kii_t* kii, KII_CB_MQTT_EVENT cb, void* userdata);

/**
 * \brief Set where kii logs what it does.
 *
 * What the MQTT task tells the callback set by kii_set_cb_mqtt_event(), the
 * event's name and its detail: at EBISU_LOG_INFO, a CONNACK or SUBACK that
 * accepts, and at EBISU_LOG_WARNING every other event. And a request kii
 * couldn't prepare or a response it couldn't keep, such as a header too long
 * for the buffer set by kii_set_req_header_buff() or a field of a response
 * too long for its own. kii_init() sets none. Set it before starting the
 * task. Built with EBISU_NO_LOG, kii logs nothing.
 *
 * What is logged of each request as it goes is the HTTP client's: khc's, set
 * by khc_set_logger(khc_t*, ebisu_logger_t*), logs at EBISU_LOG_DEBUG the
 * request's and the response's lines and headers, credentials included, and
 * at EBISU_LOG_WARNING a request that failed. Likewise each MQTT packet is
 * the MQTT client's: kmqtt's, set by kmqtt_set_logger(kmqtt_t*,
 * ebisu_logger_t*), logs at EBISU_LOG_DEBUG each it sends and receives, by
 * its type, with nothing of its payload nor of CONNECT's credentials.
 *
 * \param [out] kii kii_t instance.
 * \param [in] logger The logger, or NULL for none. It has to outlive the
 * requests and the task.
 */
void kii_set_logger(kii_t* kii, ebisu_logger_t* logger);
/**
 * \brief Set request header buffer.
 *
 * A request's headers are written in it, one after the other, as the request
 * is prepared, and cleared when it has been sent: kii's own, such as the app ID
 * and the access token, and those given to kii_api_call_append_header(). If
 * this method is not called or set NULL to the buffer, kii allocates a buffer
 * of KII_REQ_HEADER_BUFF_SIZE bytes for each request and frees it when the
 * request ends, and a request fails with KII_ERR_ALLOCATION if it can't.
 *
 * A request whose headers don't fit fails with KII_ERR_TOO_LARGE_DATA, and
 * the header is logged at EBISU_LOG_WARNING, by name. With a session, a renewal
 * of the token during a request writes its headers in the room after the
 * request's: one that doesn't fit leaves the caller the request's 403. With an
 * app ID of 8 characters and a token of 43, kii's own headers and a renewal's
 * take under 500 bytes in all; with the longest app ID, token and ETag kii
 * keeps, under 900. The application's own headers add their length.
 *
 * If you set the buffer by the method, it is used by every HTTP session initiated afterwards
 * by methods such as kii_auth_thing(), kii_post_object(), etc., until the method is called again.
 * Memory used by the buffer must therefore stay valid, and must not be used for anything else,
 * as long as the kii_t instance is in use.
 * To release it earlier, call the method with NULL first.
 *
 * \param [out] kii kii_t instance.
 * \param [in] buff Pointer to the buffer, or NULL for one allocated for each
 * request.
 * \param [in] buff_size Size of the buffer.
 */
void kii_set_req_header_buff(kii_t* kii, char* buff, size_t buff_size);

/**
 * \brief Get the ETag of the last response.
 *
 * Whole, or not at all: an ETag longer than KII_ETAG_MAX_SIZE - 1 bytes isn't
 * kept, nor one in a header the HTTP client skipped, being longer than it has
 * room for, such as khc's buffer set by khc_set_resp_header_buff(khc_t*,
 * char*, size_t). An empty ETag given to
 * kii_put_object() or kii_patch_object() sends no If-Match, which would make
 * an update meant to be conditional unconditional. So kii_get_object(),
 * kii_post_object(), kii_put_object() and kii_patch_object() return
 * KII_ERR_TOO_LARGE_DATA for a 2xx response whose ETag isn't kept, or that had
 * a header skipped and no ETag kept, though they read or wrote the object.
 *
 * It is kii_t's, and stays as it is until the next response comes: it can be
 * given as it is to kii_put_object() or kii_patch_object(), or to
 * kii_api_call_append_header() after kii_api_call_start(), for the If-Match of
 * that request. Then it is that response's. A request that gets no response,
 * its connection, sending or receiving failing before the status line, leaves
 * it, so that the request can be tried again with it. One whose response is
 * cut short after its status line leaves what that response gave, which may
 * be none. With a session, the response to a renewal of the token isn't the
 * application's, nor a refusal of the token once the request is sent again:
 * neither changes it.
 *
 * \param [in] kii kii_t instance.
 * \return The ETag, or "" if the response had none, or none kii kept.
 */
const char* kii_get_etag(kii_t* kii);

/**
 * \brief Get HTTP status code.
 *
 * \param [in] kii kii_t instance.
 * \return HTTP status code.
 */
uint16_t kii_get_resp_status(kii_t* kii);

/**
 * \brief Why the HTTP socket failed, in the last call.
 *
 * After KII_ERR_SOCK_CONNECT, KII_ERR_SOCK_SEND or KII_ERR_SOCK_RECV, why, as
 * the HTTP client set by kii_set_http() tells it in
 * ebisu_http_response_t::sock_error: what the socket's last_error said, for
 * khc, as khc_get_sock_error(khc_t*, long*) gives it, such as a host that
 * didn't resolve, a certificate refused, a timeout, a connection closed. Where a call made several requests, renewing the session's token
 * for instance, it is the last one's.
 *
 * \param [in] kii kii_t instance.
 * \param [out] out_detail More of it, or 0. May be NULL.
 * \return Why, or EBISU_SOCK_ERROR_NONE when the socket can't tell or nothing
 * failed.
 */
ebisu_sock_error_t kii_get_sock_error(kii_t* kii, long* out_detail);

/**
 * \brief Why the MQTT task's connection failed.
 *
 * Called from the callback set by kii_set_cb_mqtt_event(), in the task, after
 * KII_MQTT_EVENT_CONNECT_FAILED, KII_MQTT_EVENT_SEND_FAILED or
 * KII_MQTT_EVENT_RECV_FAILED: why, as the MQTT client set by kii_set_mqtt()
 * told it in ebisu_mqtt_status_t::sock_error. For kmqtt, that is what its
 * socket's last_error said; for another client, what it makes of its own
 * library's error. Such as a host that didn't resolve, a connection refused,
 * a certificate refused, a timeout, a connection closed.
 *
 * \param [in] kii kii_t instance.
 * \param [out] out_detail More of it, or 0. May be NULL.
 * \return Why, or EBISU_SOCK_ERROR_NONE when the client can't tell.
 */
ebisu_sock_error_t kii_get_mqtt_sock_error(kii_t* kii, long* out_detail);

/**
 * \brief Get the server's time, from the Date header of the last response.
 *
 * kii reads it from the header lines the HTTP client hands it, as
 * ebisu_http_date.h describes, which says which forms are taken and which
 * dates refused.
 *
 * Every API call starts with it cleared, so it never comes from an earlier
 * call. Where a call gets several responses, renewing the session's token for
 * instance, it is the date of the response whose status kii_get_resp_status()
 * gives: the request's own, sent again or not.
 *
 * \param [in] kii kii_t instance.
 * \return Seconds since 1970-01-01T00:00:00Z when that response had a Date
 * header, -1 otherwise.
 */
int64_t kii_get_resp_date(kii_t* kii);

/**
 * \brief Get response body length.
 * If the response is chunked, decoded response body length is returned.
 * It is how much of the buffer set by kii_set_buff() is the body, which is
 * not a string.
 *
 * \param [in] kii kii_t instance.
 * \return Length of response body.
 */
size_t kii_get_resp_body_length(kii_t* kii);

/**
 * \brief Send the "kii-m: 0" header with subsequent requests.
 *
 * Off by default. When enabled, every request carries the header, those built
 * with kii_api_call_start() included.
 *
 * \param [out] kii kii_t instance.
 * \param [in] flag true to send the header, false to stop sending it.
 */
void kii_set_use_m_0_header_flag(kii_t* kii, bool flag);

/**
 * \brief Cancel the request being prepared with kii_api_call_start().
 *
 * Its headers are cleared, and a reader given to
 * kii_api_call_set_body_reader() is forgotten. A call started and never run
 * or cancelled is forgotten as well by the next request, whatever API makes
 * it.
 *
 * \param [in] kii kii_t instance.
 */
void kii_cancel_request_being_prepared(kii_t* kii);

/**
 * \brief Represents MQTT task state
 *
 * The task drives the MQTT client set by kii_set_mqtt() a whole operation at a
 * time, so it enters a state for each: what 1.x took in several steps, a
 * packet at a time, is one. The states of those steps keep their values, and
 * are never entered.
 */
typedef enum
{
    KII_MQTT_ST_INSTALL_PUSH, /**< \brief Installing push. */
    KII_MQTT_ST_GET_ENDPOINT, /**< \brief Getting MQTT endpoint. */
    /** \brief Connecting to the broker, with the MQTT client's connect:
     * the connection, CONNECT and CONNACK. */
    KII_MQTT_ST_SOCK_CONNECT,
    KII_MQTT_ST_SEND_CONNECT, /**< \brief Not entered: part of KII_MQTT_ST_SOCK_CONNECT. */
    KII_MQTT_ST_RECV_CONNACK, /**< \brief Not entered: part of KII_MQTT_ST_SOCK_CONNECT. */
    KII_MQTT_ST_SEND_SUBSCRIBE, /**< \brief Not entered: part of KII_MQTT_ST_RECV_SUBACK. */
    /** \brief Subscribing, with the MQTT client's subscribe: SUBSCRIBE and
     * SUBACK. */
    KII_MQTT_ST_RECV_SUBACK,
    /** \brief Waiting for what the broker sends, with the MQTT client's wait,
     * which receives messages, and keeps the connection alive. */
    KII_MQTT_ST_RECV_READY,
    KII_MQTT_ST_RECV_MSG, /**< \brief Not entered: part of KII_MQTT_ST_RECV_READY. */
    KII_MQTT_ST_SEND_PINGREQ, /**< \brief Not entered: part of KII_MQTT_ST_RECV_READY. */
    KII_MQTT_ST_SEND_PUBLISH, /**< \brief Sending the message kii_mqtt_publish() was given. */
    KII_MQTT_ST_RECONNECT, /**< \brief Re-establishing connection. */
    KII_MQTT_ST_ERR_EXIT, /**< \brief Exiting due to un-recoverble error. */
    KII_MQTT_ST_DISCONTINUED, /**< \brief Task discontinued by the application . */
} kii_mqtt_task_state_t;

/**
 * \brief MQTT error codes.
 */
typedef enum
{
    KII_MQTT_ERR_OK, /**< \brief No errors so far. */
    KII_MQTT_ERR_INSTALLATION, /**< \brief Un-recoverble error in push installation. */
    KII_MQTT_ERR_GET_ENDPOINT, /**< \brief Un-recoverble error in getting MQTT endpoint. */
    KII_MQTT_ERR_INSUFFICIENT_BUFF, /**< \brief The MQTT client's room is too small for CONNECT or SUBSCRIBE: kmqtt's buffer set by kmqtt_set_buff(), or none. */
    /** \brief The broker refused the credentials of a task started with
     * kii_start_mqtt_task_with_endpoint(), and the callback set by
     * kii_set_cb_mqtt_credentials() gave no new ones, or there is none. */
    KII_MQTT_ERR_CREDENTIALS,
    /** \brief The MQTT client set by kii_set_mqtt() refused to connect with
     * what the task gave it, as it would however long the task waited: kmqtt
     * without a socket, or with a receive timeout that leaves the keep-alive
     * no room, as kmqtt_set_socket(kmqtt_t*, ebisu_socket_t*, uint32_t)
     * says. Added after the others, so that they keep their values. */
    KII_MQTT_ERR_CLIENT
} kii_mqtt_error_t;

/**
 * \brief Stores MQTT task information.
 */
typedef struct {
    kii_mqtt_error_t error; /**< Last reported error. */
    kii_mqtt_task_state_t task_state; /**< Current task state. */
} kii_mqtt_task_info_t;

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC visibility pop
#endif

#ifdef __cplusplus
}
#endif

#endif
/* vim:set ts=4 sts=4 sw=4 et fenc=UTF-8 ff=unix: */

