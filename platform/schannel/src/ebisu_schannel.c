/* platform's Schannel port: a socket over Winsock 2 and Schannel.
 *
 * The TLS client follows the SSPI sequence Microsoft documents for Schannel:
 * AcquireCredentialsHandle(), then InitializeSecurityContext() until the
 * handshake is done, EncryptMessage() and DecryptMessage() for the data, and
 * ApplyControlToken(SCHANNEL_SHUTDOWN) with one more
 * InitializeSecurityContext() for the close_notify alert.
 *
 * Schannel does not do any I/O itself. It takes what has been received and
 * says what it needs next, so this file keeps the bytes received but not yet
 * used in ebisu_schannel_socket_t#recv_buf; see ebisu_schannel.h. */

#include "ebisu_schannel.h"

#include <ebisu_dns.h>
#include <ebisu_mem.h>

#include <ws2tcpip.h>
#include <schannel.h>
#include <wincrypt.h>

#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The largest TLS record: a 5-byte header and at most 2^14 + 2048 bytes
   after it (RFC 5246, 6.2.3; TLS 1.3 allows less). recv_buf always starts at
   a record boundary, so it always has room for the rest of the record it
   starts with. */
#define TLS_MAX_RECORD_SIZE (5 + 16384 + 2048)

/* The first byte of a TLS record's header, for an alert. */
#define TLS_CONTENT_TYPE_ALERT 21

/* Requested of InitializeSecurityContext() for every call on a context.
   ALLOCATE_MEMORY has Schannel allocate the output tokens, which are freed
   with FreeContextBuffer(). EXTENDED_ERROR has it write a TLS alert when the
   handshake fails, to be sent to the server like any other output. */
static const ULONG isc_flags =
    ISC_REQ_SEQUENCE_DETECT |
    ISC_REQ_REPLAY_DETECT |
    ISC_REQ_CONFIDENTIALITY |
    ISC_REQ_EXTENDED_ERROR |
    ISC_REQ_ALLOCATE_MEMORY |
    ISC_REQ_STREAM;

typedef enum {
    READ_OK,
    READ_TIMEOUT,
    READ_EOF,
    READ_ERROR
} read_result_t;

typedef enum {
    DECRYPT_OK,
    DECRYPT_INCOMPLETE,
    DECRYPT_CLOSED,
    DECRYPT_ERROR
} decrypt_result_t;

#ifdef EBISU_NO_LOG
/* Built without logging, a diagnostic is left out, its message too, and its
   arguments aren't evaluated. */
#define log_to(logger, level, ...) ((void)0)
#define log_code(ctx, code, ...) ((void)0)
#else
/* Sends a diagnostic to logger. Without one, it goes nowhere. */
#define log_to(logger, level, ...) ebisu_log((logger), (level), __VA_ARGS__)

/* Logs what failed with a Winsock, Win32, SSPI or certificate error code, as
   log_code_to() does, to the socket's logger. */
#define log_code(ctx, code, ...) log_code_to((ctx)->logger, (code), __VA_ARGS__)
#endif

/* Looking the host up and connecting, with log_to() defined above. By its path
   from here, so that a build of this file by hand needs no include directory
   more. */
#include "../../win32/src/ebisu_win32_connect.h"

#ifndef SECURITY_FLAG_IGNORE_CERT_CN_INVALID
/* wininet.h's, which SSL_EXTRA_CERT_CHAIN_POLICY_PARA's fdwChecks takes. */
#define SECURITY_FLAG_IGNORE_CERT_CN_INVALID 0x00001000
#endif

/* Says why the operation failing now failed, for last_error. */
/* How long the handshake may take, in seconds, 0 for no bound: its own
   timeout, or else the connect timeout. */
static unsigned int handshake_seconds(const ebisu_schannel_socket_t* ctx)
{
    return ctx->to_handshake > 0 ? ctx->to_handshake : ctx->to_connect;
}

static void set_error(ebisu_schannel_socket_t* ctx, ebisu_sock_error_t error, long detail)
{
    ctx->error = error;
    ctx->error_detail = detail;
}

/* What a Winsock error is, on a connection made. */
static ebisu_sock_error_t wsa_error(int code)
{
    switch (code) {
        case WSAETIMEDOUT:
            return EBISU_SOCK_ERROR_TIMEOUT;
        case WSAECONNRESET:
        case WSAECONNABORTED:
        case WSAESHUTDOWN:
        case WSAENOTCONN:
            return EBISU_SOCK_ERROR_CLOSED;
        default:
            return EBISU_SOCK_ERROR_OTHER;
    }
}

static void set_buffer(SecBuffer* buffer, unsigned long type, void* data,
        size_t size)
{
    buffer->BufferType = type;
    buffer->pvBuffer = data;
    buffer->cbBuffer = (unsigned long)size;
}

static void set_buffer_desc(SecBufferDesc* desc, SecBuffer* buffers,
        unsigned long count)
{
    desc->ulVersion = SECBUFFER_VERSION;
    desc->cBuffers = count;
    desc->pBuffers = buffers;
}

static ebisu_sock_code_t schannel_connect(ebisu_socket_t* self, const char* host,
        uint16_t port);
static ebisu_sock_code_t schannel_send(ebisu_socket_t* self, const char* buffer,
        size_t length, size_t* out_sent_length);
static ebisu_sock_code_t schannel_recv(ebisu_socket_t* self, char* buffer,
        size_t length_to_read, size_t* out_actual_length);
static ebisu_sock_code_t schannel_close(ebisu_socket_t* self);
static bool schannel_recv_timed_out(ebisu_socket_t* self);
static ebisu_sock_error_t schannel_last_error(ebisu_socket_t* self, long* out_detail);
static bool schannel_recv_wait(ebisu_socket_t* self, uint32_t timeout_ms);

static const ebisu_socket_ops_t schannel_ops = {
    schannel_connect,
    schannel_send,
    schannel_recv,
    schannel_close,
    schannel_recv_timed_out,
    schannel_last_error,
    schannel_recv_wait
};

void ebisu_schannel_socket_init(
        ebisu_schannel_socket_t* ctx,
        unsigned int to_recv,
        unsigned int to_send)
{
    memset(ctx, 0, sizeof(*ctx));
    ctx->base.ops = &schannel_ops;
    ctx->to_recv = to_recv;
    ctx->to_send = to_send;
    ctx->to_connect = to_send;
    ctx->socket = INVALID_SOCKET;
}

void ebisu_schannel_socket_set_connect_timeout(ebisu_schannel_socket_t* sock,
        unsigned int seconds)
{
    sock->to_connect = seconds;
}

void ebisu_schannel_socket_set_handshake_timeout(ebisu_schannel_socket_t* sock,
        unsigned int seconds)
{
    sock->to_handshake = seconds;
}

void ebisu_schannel_socket_set_setup(ebisu_schannel_socket_t* sock,
        ebisu_socket_setup_t setup, void* userdata)
{
    sock->setup = setup;
    sock->setup_userdata = userdata;
}

bool ebisu_schannel_tls_init_options(ebisu_schannel_tls_t* tls,
        const ebisu_tls_options_t* options)
{
    const char* refused = NULL;
    memset(tls, 0, sizeof(*tls));
    if (options->ca != NULL) {
        refused = "ca";
    } else if (options->ca_file != NULL) {
        refused = "ca_file";
    } else if (options->resumption != EBISU_TLS_RESUMPTION_DEFAULT) {
        refused = "resumption";
    } else if (options->verify == EBISU_TLS_VERIFY_PIN && options->pin == NULL) {
        refused = "pin";
    } else if ((unsigned int)options->verify > EBISU_TLS_VERIFY_NONE) {
        refused = "verify";
    }
    if (refused != NULL) {
        return refuse(options->logger, refused);
    }
    tls->verify = options->verify;
    if (options->verify == EBISU_TLS_VERIFY_PIN) {
        memcpy(tls->pin, options->pin, sizeof(tls->pin));
    }
    tls->clock = options->clock;
    tls->to_handshake = options->to_handshake;
    return true;
}

bool ebisu_schannel_socket_init_options(ebisu_schannel_socket_t* sock,
        const ebisu_schannel_tls_t* tls, const ebisu_socket_options_t* options)
{
    ebisu_schannel_socket_init(sock, options->to_recv, options->to_send);
    if (options->to_connect > 0) {
        sock->to_connect = options->to_connect;
    }
    sock->logger = options->logger;
    sock->keepalive_idle = options->keepalive_idle;
    sock->keepalive_interval = options->keepalive_interval;
    sock->keepalive_count = options->keepalive_count;
    sock->nodelay = options->nodelay;
    sock->setup = options->setup;
    sock->setup_userdata = options->setup_userdata;
    sock->verify = tls->verify;
    memcpy(sock->pin, tls->pin, sizeof(sock->pin));
    sock->clock = tls->clock;
    sock->to_handshake = tls->to_handshake;
    return takes_keepalive(options);
}

void ebisu_schannel_socket_set_clock(ebisu_schannel_socket_t* sock, ebisu_clock_t* clock)
{
    sock->clock = clock;
}

bool ebisu_schannel_socket_set_verify(ebisu_schannel_socket_t* sock,
        ebisu_tls_verify_t verify, const unsigned char* pin)
{
    switch (verify) {
        case EBISU_TLS_VERIFY_FULL:
        case EBISU_TLS_VERIFY_CHAIN:
        case EBISU_TLS_VERIFY_NONE:
            memset(sock->pin, 0, sizeof(sock->pin));
            break;
        case EBISU_TLS_VERIFY_PIN:
            if (pin == NULL) {
                return false;
            }
            memcpy(sock->pin, pin, sizeof(sock->pin));
            break;
        default:
            return false;
    }
    sock->verify = verify;
    return true;
}

void ebisu_schannel_socket_set_logger(ebisu_schannel_socket_t* sock, ebisu_logger_t* logger)
{
    sock->logger = logger;
}

void ebisu_schannel_socket_set_keepalive(ebisu_schannel_socket_t* sock,
        unsigned int idle_s, unsigned int interval_s, unsigned int count)
{
    sock->keepalive_idle = idle_s;
    sock->keepalive_interval = interval_s;
    sock->keepalive_count = count;
}

void ebisu_schannel_socket_set_nodelay(ebisu_schannel_socket_t* sock, bool nodelay)
{
    sock->nodelay = nodelay;
}

/* Set once connected, and cleared by teardown(). */
const char* ebisu_schannel_socket_get_protocol(const ebisu_schannel_socket_t* sock)
{
    return sock->protocol;
}

const char* ebisu_schannel_socket_get_cipher(const ebisu_schannel_socket_t* sock)
{
    return sock->cipher[0] != '\0' ? sock->cipher : NULL;
}

/* Keeps what the connection negotiated, as far as Windows says. */
static void note_negotiated(ebisu_schannel_socket_t* ctx)
{
    SecPkgContext_ConnectionInfo info;
    if (QueryContextAttributesA(&ctx->ctxt, SECPKG_ATTR_CONNECTION_INFO, &info) == SEC_E_OK) {
#ifdef SP_PROT_TLS1_3_CLIENT
        if ((info.dwProtocol & SP_PROT_TLS1_3_CLIENT) != 0) {
            ctx->protocol = "TLSv1.3";
        } else
#endif
        if ((info.dwProtocol & SP_PROT_TLS1_2_CLIENT) != 0) {
            ctx->protocol = "TLSv1.2";
        } else if ((info.dwProtocol & SP_PROT_TLS1_1_CLIENT) != 0) {
            ctx->protocol = "TLSv1.1";
        } else if ((info.dwProtocol & SP_PROT_TLS1_0_CLIENT) != 0) {
            ctx->protocol = "TLSv1";
        }
    }
#ifdef SECPKG_ATTR_CIPHER_INFO
    SecPkgContext_CipherInfo cipher;
    memset(&cipher, 0, sizeof(cipher));
    cipher.dwVersion = SECPKGCONTEXT_CIPHERINFO_V1;
    if (QueryContextAttributesW(&ctx->ctxt, SECPKG_ATTR_CIPHER_INFO, &cipher) == SEC_E_OK &&
            WideCharToMultiByte(CP_UTF8, 0, cipher.szCipherSuite, -1, ctx->cipher,
                (int)sizeof(ctx->cipher), NULL, NULL) == 0) {
        ctx->cipher[0] = '\0';
    }
#endif
}

/* Whether the handshake failed as the server and Windows have no TLS version or
   cipher suite in common, from the first bytes the server sent: an alert that
   says so, handshake_failure, protocol_version or insufficient_security, or a
   record of a TLS older than 1.2. Read from what came off the socket, as
   Schannel's status doesn't tell which alert it was. */
static int is_mismatch(const ebisu_schannel_socket_t* ctx)
{
    const unsigned char* b = ctx->first_bytes;
    if (ctx->first_len >= 7 && b[0] == 21 && b[1] == 3 && b[5] == 2) {
        return b[6] == 40 || b[6] == 70 || b[6] == 71;
    }
    /* A content type of TLS's, 20 to 23, and SSL 3.0 to TLS 1.1. */
    return ctx->first_len >= 3 && b[0] >= 20 && b[0] <= 23 && b[1] == 3 && b[2] < 3;
}

/* Releases everything the connection holds, whatever state it is in, and
   leaves the context ready for the next schannel_connect(). */
static void teardown(ebisu_schannel_socket_t* ctx)
{
    if (ctx->socket != INVALID_SOCKET) {
        closesocket(ctx->socket);
        ctx->socket = INVALID_SOCKET;
    }
    if (ctx->has_ctxt) {
        DeleteSecurityContext(&ctx->ctxt);
        ctx->has_ctxt = 0;
    }
    /* The credentials are every socket's, and stay. */
    ctx->has_cred = 0;
    /* What was decrypted in place, and what was about to be encrypted, are
       requests and responses, with their tokens and passwords. */
    if (ctx->recv_buf != NULL) {
        ebisu_secure_zero(ctx->recv_buf, TLS_MAX_RECORD_SIZE);
    }
    free(ctx->recv_buf);
    ctx->recv_buf = NULL;
    if (ctx->send_buf != NULL) {
        ebisu_secure_zero(ctx->send_buf, ctx->sizes.cbHeader +
                ctx->sizes.cbMaximumMessage + ctx->sizes.cbTrailer);
    }
    free(ctx->send_buf);
    ctx->send_buf = NULL;
    ctx->first_len = 0;
    ctx->protocol = NULL;
    ctx->cipher[0] = '\0';
    ctx->recv_len = 0;
    ctx->record_len = 0;
    ctx->plain = NULL;
    ctx->plain_len = 0;
    ctx->peer_closed = 0;
    ctx->kept_failure = 0;
}

static SOCKET tcp_connect(ebisu_schannel_socket_t* ctx, uint16_t port)
{
    ebisu_sock_error_t error = EBISU_SOCK_ERROR_OTHER;
    long detail = 0;
    SOCKET sock = connect_to_host(ctx->host, port, ctx->to_connect, ctx->logger, ctx->setup,
            ctx->setup_userdata, &error, &detail, ctx->last_address, &ctx->last_address_size);
    if (sock == INVALID_SOCKET) {
        set_error(ctx, error, detail);
        return INVALID_SOCKET;
    }

    /* A send that cannot complete within the timeout fails, and the
       connection is given up. There is no SO_RCVTIMEO: read_some() waits
       for the receive timeout itself. */
    if (ctx->to_send > 0) {
        DWORD ms = ctx->to_send > MAXDWORD / 1000 ? MAXDWORD : ctx->to_send * 1000;
        if (setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO,
                    (const char*)&ms, sizeof(ms)) != 0) {
            int code = WSAGetLastError();
            log_code(ctx, (unsigned long)code, "setsockopt(SO_SNDTIMEO)");
            set_error(ctx, EBISU_SOCK_ERROR_OTHER, code);
            closesocket(sock);
            return INVALID_SOCKET;
        }
    }
    const tcp_options_t options = {
        ctx->keepalive_idle, ctx->keepalive_interval, ctx->keepalive_count, ctx->nodelay
    };
    set_tcp_options(sock, &options, ctx->logger);
    return sock;
}

static int send_all(ebisu_schannel_socket_t* ctx, const char* data, size_t length)
{
    while (length > 0) {
        int chunk = length > INT_MAX ? INT_MAX : (int)length;
        int sent = send(ctx->socket, data, chunk, 0);
        if (sent == SOCKET_ERROR) {
            int code = WSAGetLastError();
            log_code(ctx, (unsigned long)code, "failed to send");
            set_error(ctx, wsa_error(code), code);
            return -1;
        }
        data += sent;
        length -= (size_t)sent;
    }
    return 0;
}

/* Appends whatever the peer has sent to recv_buf, waiting up to to_recv for
 * something to arrive.
 *
 * The wait is select()'s, rather than a recv() ended by SO_RCVTIMEO: Winsock
 * documents a socket on which a receive has timed out as being in an
 * indeterminate state, and liable to lose data, and the MQTT task goes on
 * using its socket after every idle timeout. A recv() that only starts once
 * select() has seen data, the end of the stream or an error never blocks, so
 * a timeout here leaves the socket as it was, and the TLS stream with it. */
static read_result_t read_ready(ebisu_schannel_socket_t* ctx);

static read_result_t read_some(ebisu_schannel_socket_t* ctx)
{
    if (ctx->recv_len == TLS_MAX_RECORD_SIZE) {
        log_to(ctx->logger, EBISU_LOG_ERROR, "a TLS record larger than %d bytes.",
                TLS_MAX_RECORD_SIZE);
        set_error(ctx, EBISU_SOCK_ERROR_TLS, 0);
        return READ_ERROR;
    }

    fd_set readable;
    FD_ZERO(&readable);
    FD_SET(ctx->socket, &readable);
    /* For to_recv, or, in a handshake with a time to take, for what is left
       of that if it is less: the receive timeout bounds each wait for the
       server, and not how many a handshake takes. */
    bool bounded = ctx->to_recv > 0;
    ULONGLONG wait_ms = (ULONGLONG)ctx->to_recv * 1000;
    if (ctx->handshaking) {
        const ULONGLONG limit_ms = (ULONGLONG)handshake_seconds(ctx) * 1000;
        const ULONGLONG gone_ms = GetTickCount64() - ctx->handshake_start_ms;
        const ULONGLONG left_ms = gone_ms >= limit_ms ? 0 : limit_ms - gone_ms;
        if (!bounded || left_ms < wait_ms) {
            wait_ms = left_ms;
        }
        bounded = true;
    }
    struct timeval timeout;
    timeout.tv_sec = wait_ms / 1000 > LONG_MAX ? LONG_MAX : (long)(wait_ms / 1000);
    timeout.tv_usec = (long)(wait_ms % 1000) * 1000;
    /* Winsock ignores the first argument. */
    int ready = select(0, &readable, NULL, NULL, bounded ? &timeout : NULL);
    if (ready == SOCKET_ERROR) {
        int code = WSAGetLastError();
        log_code(ctx, (unsigned long)code, "select failed");
        set_error(ctx, EBISU_SOCK_ERROR_OTHER, code);
        return READ_ERROR;
    }
    if (ready == 0) {
        set_error(ctx, EBISU_SOCK_ERROR_TIMEOUT, 0);
        return READ_TIMEOUT;
    }
    return read_ready(ctx);
}

/* Reads what the socket has, once select() has seen it ready, which never
   blocks. */
static read_result_t read_ready(ebisu_schannel_socket_t* ctx)
{
    size_t room = TLS_MAX_RECORD_SIZE - ctx->recv_len;
    if (room == 0) {
        log_to(ctx->logger, EBISU_LOG_ERROR, "a TLS record larger than %d bytes.",
                TLS_MAX_RECORD_SIZE);
        set_error(ctx, EBISU_SOCK_ERROR_TLS, 0);
        return READ_ERROR;
    }
    int received = recv(ctx->socket, ctx->recv_buf + ctx->recv_len,
            (int)room, 0);
    if (received == SOCKET_ERROR) {
        int code = WSAGetLastError();
        log_code(ctx, (unsigned long)code, "failed to receive");
        set_error(ctx, wsa_error(code), code);
        return READ_ERROR;
    }
    if (received == 0) {
        set_error(ctx, EBISU_SOCK_ERROR_CLOSED, 0);
        return READ_EOF;
    }
    ctx->recv_len += (size_t)received;
    return READ_OK;
}

/* After InitializeSecurityContext() or DecryptMessage(), a SECBUFFER_EXTRA
   buffer gives the number of bytes at the end of the input that it did not
   use, which are the start of the next message. Keeps those, and only those,
   at the start of recv_buf. */
static void keep_extra(ebisu_schannel_socket_t* ctx, const SecBuffer* buffers,
        unsigned long count)
{
    size_t extra = 0;
    for (unsigned long i = 0; i < count; ++i) {
        if (buffers[i].BufferType == SECBUFFER_EXTRA) {
            extra = buffers[i].cbBuffer;
        }
    }
    memmove(ctx->recv_buf, ctx->recv_buf + ctx->recv_len - extra, extra);
    ctx->recv_len = extra;
}

/* Whether the host is an IPv4 or IPv6 address, in any form a lookup takes for
   one, with a scope or without, and no name: its bytes then, and how many. */
static bool host_is_address(const ebisu_schannel_socket_t* ctx, unsigned char out[16],
        DWORD* out_length)
{
    ebisu_dns_addr_t address;
    if (!ebisu_dns_parse_address(NULL, ctx->host, strlen(ctx->host), 0, true, &address)) {
        return false;
    }
    *out_length = address.family == EBISU_DNS_IPV4 ? 4 : 16;
    memcpy(out, address.bytes, *out_length);
    return true;
}

/* Runs the handshake. What the server sends is read into recv_buf, and
   whatever is left in it at the end is the start of the application data. */
static int handshake(ebisu_schannel_socket_t* ctx)
{
    for (;;) {
        SecBuffer in[2];
        SecBufferDesc in_desc;
        set_buffer(&in[0], SECBUFFER_TOKEN, ctx->recv_buf, ctx->recv_len);
        set_buffer(&in[1], SECBUFFER_EMPTY, NULL, 0);
        set_buffer_desc(&in_desc, in, 2);

        SecBuffer out[1];
        SecBufferDesc out_desc;
        set_buffer(&out[0], SECBUFFER_TOKEN, NULL, 0);
        set_buffer_desc(&out_desc, out, 1);

        /* The target name is what Schannel sends as SNI: none for an address,
           which is no name, as RFC 6066 has it. */
        unsigned char address[16];
        DWORD address_length = 0;
        const bool is_address = host_is_address(ctx, address, &address_length);
        const int first = !ctx->has_ctxt;
        ULONG attrs = 0;
        SECURITY_STATUS status = InitializeSecurityContextA(
                &ctx->cred,
                first ? NULL : &ctx->ctxt,
                is_address ? NULL : (SEC_CHAR*)ctx->host,
                isc_flags,
                0,
                0,
                first ? NULL : &in_desc,
                0,
                &ctx->ctxt,
                &out_desc,
                &attrs,
                NULL);
        if (first && !FAILED(status)) {
            ctx->has_ctxt = 1;
        }

        /* Whatever Schannel has written goes to the server, even when the
           handshake has failed, as it is then an alert saying why. */
        int sent = 0;
        if (out[0].pvBuffer != NULL) {
            if (out[0].cbBuffer > 0) {
                sent = send_all(ctx, out[0].pvBuffer, out[0].cbBuffer);
            }
            FreeContextBuffer(out[0].pvBuffer);
        }

        if (status == SEC_E_INCOMPLETE_MESSAGE) {
            /* Keep all of it, and wait for the rest of the record. */
        } else if (status == SEC_E_OK || status == SEC_I_CONTINUE_NEEDED) {
            if (sent != 0) {
                return -1;
            }
            keep_extra(ctx, in, 2);
            if (status == SEC_E_OK) {
                return 0;
            }
            if (ctx->recv_len > 0) {
                /* The server's next message has arrived already. */
                continue;
            }
        } else {
            log_code(ctx, (unsigned long)status, "TLS handshake failed");
            if (is_mismatch(ctx)) {
                log_to(ctx->logger, EBISU_LOG_ERROR,
                        "%s may take only TLS older than 1.2, or none of the cipher suites "
                        "Windows enables.", ctx->host);
                set_error(ctx, EBISU_SOCK_ERROR_TLS_MISMATCH, (long)status);
            } else {
                set_error(ctx, EBISU_SOCK_ERROR_TLS, (long)status);
            }
            return -1;
        }

        switch (read_some(ctx)) {
            case READ_OK:
                /* Until Schannel has taken a record, what the server sent
                   first is at the start of recv_buf. */
                if (ctx->first_len < sizeof(ctx->first_bytes)) {
                    ctx->first_len = ctx->recv_len < sizeof(ctx->first_bytes) ?
                        ctx->recv_len : sizeof(ctx->first_bytes);
                    memcpy(ctx->first_bytes, ctx->recv_buf, ctx->first_len);
                }
                break;
            case READ_TIMEOUT:
                log_to(ctx->logger, EBISU_LOG_ERROR, "TLS handshake timed out.");
                return -1;
            case READ_EOF:
                log_to(ctx->logger, EBISU_LOG_ERROR,
                        "the server closed the connection during the TLS handshake.");
                return -1;
            default:
                return -1;
        }
    }
}

/* Checks the server's certificate: a chain to a root in the Windows root
 * store, the certificate valid for server authentication, issued for the host
 * name connected to, and in date. These are the checks Microsoft documents for
 * validating a server certificate by hand, with CertGetCertificateChain() and
 * CertVerifyCertificateChainPolicy(CERT_CHAIN_POLICY_SSL).
 *
 * Done here rather than by Schannel, with SCH_CRED_AUTO_CRED_VALIDATION,
 * because wine's Schannel accepts any certificate whatever it is asked:
 * self-signed, expired or issued for another name. Wine's crypt32 does
 * validate, and its root store is the CA bundle of the system it runs on, so
 * this way the certificate is checked on both. Revocation is not checked,
 * which Schannel does only when asked to either. */
/* FILETIME counts 100 ns intervals from 1601-01-01, 11644473600 seconds
   before the Unix epoch. */
static const ULONGLONG FILETIME_EPOCH_SECONDS = 11644473600ULL;

static FILETIME filetime_of(int64_t seconds)
{
    ULARGE_INTEGER t;
    t.QuadPart = ((ULONGLONG)seconds + FILETIME_EPOCH_SECONDS) * 10000000ULL;
    FILETIME ft;
    ft.dwLowDateTime = t.LowPart;
    ft.dwHighDateTime = t.HighPart;
    return ft;
}

static int64_t seconds_of(FILETIME ft)
{
    ULARGE_INTEGER t;
    t.LowPart = ft.dwLowDateTime;
    t.HighPart = ft.dwHighDateTime;
    return (int64_t)(t.QuadPart / 10000000ULL) - (int64_t)FILETIME_EPOCH_SECONDS;
}

/* Whether the SHA-256 of length bytes at data is pin. */
static bool hashes_to(const BYTE* data, DWORD length, const unsigned char* pin)
{
    BYTE hash[EBISU_TLS_PIN_SIZE];
    DWORD hash_length = sizeof(hash);
    unsigned char differ = 0;
    if (!CryptHashCertificate2(L"SHA256", 0, NULL, data, length, hash, &hash_length) ||
            hash_length != EBISU_TLS_PIN_SIZE) {
        return false;
    }
    for (size_t i = 0; i < EBISU_TLS_PIN_SIZE; ++i) {
        differ |= (unsigned char)(hash[i] ^ pin[i]);
    }
    return differ == 0;
}

/* Whether the certificate, or its public key's SubjectPublicKeyInfo, encoded
   again in DER, has the pin. */
static bool matches_pin(PCCERT_CONTEXT cert, const unsigned char* pin)
{
    if (hashes_to(cert->pbCertEncoded, cert->cbCertEncoded, pin)) {
        return true;
    }
    BYTE* spki = NULL;
    DWORD spki_length = 0;
    if (!CryptEncodeObjectEx(X509_ASN_ENCODING, X509_PUBLIC_KEY_INFO,
                &cert->pCertInfo->SubjectPublicKeyInfo, CRYPT_ENCODE_ALLOC_FLAG, NULL,
                &spki, &spki_length)) {
        return false;
    }
    bool matches = hashes_to(spki, spki_length, pin);
    LocalFree(spki);
    return matches;
}

/* Whether the certificate is issued for the address, of length bytes: whether
   its subjectAltName has it as an iPAddress. */
static bool is_issued_for_address(PCCERT_CONTEXT cert, const unsigned char* address, DWORD length)
{
    PCERT_EXTENSION extension = CertFindExtension(szOID_SUBJECT_ALT_NAME2,
            cert->pCertInfo->cExtension, cert->pCertInfo->rgExtension);
    if (extension == NULL) {
        return false;
    }
    CERT_ALT_NAME_INFO* names = NULL;
    DWORD names_size = 0;
    if (!CryptDecodeObjectEx(X509_ASN_ENCODING, X509_ALTERNATE_NAME, extension->Value.pbData,
                extension->Value.cbData, CRYPT_DECODE_ALLOC_FLAG, NULL, &names, &names_size)) {
        return false;
    }
    bool found = false;
    for (DWORD i = 0; i < names->cAltEntry && !found; ++i) {
        const CERT_ALT_NAME_ENTRY* entry = &names->rgAltEntry[i];
        found = entry->dwAltNameChoice == CERT_ALT_NAME_IP_ADDRESS &&
            entry->IPAddress.cbData == length &&
            memcmp(entry->IPAddress.pbData, address, length) == 0;
    }
    LocalFree(names);
    return found;
}

static int verify_server_certificate(ebisu_schannel_socket_t* ctx)
{
    PCCERT_CONTEXT cert = NULL;
    SECURITY_STATUS status = QueryContextAttributesA(
            &ctx->ctxt, SECPKG_ATTR_REMOTE_CERT_CONTEXT, &cert);
    if (status != SEC_E_OK || cert == NULL) {
        log_code(ctx, (unsigned long)status, "no server certificate");
        set_error(ctx, EBISU_SOCK_ERROR_VERIFY, (long)status);
        return -1;
    }

    int result = -1;
    PCCERT_CHAIN_CONTEXT chain = NULL;
    if (ctx->verify == EBISU_TLS_VERIFY_PIN) {
        /* The certificate alone: its chain, dates and names aside. */
        if (matches_pin(cert, ctx->pin)) {
            result = 0;
        } else {
            log_to(ctx->logger, EBISU_LOG_ERROR,
                    "server certificate for %s rejected: neither it nor its public key has the pin",
                    ctx->host);
            set_error(ctx, EBISU_SOCK_ERROR_VERIFY, (long)TRUST_E_EXPLICIT_DISTRUST);
        }
        goto done;
    }
    WCHAR server_name[256];
    if (MultiByteToWideChar(CP_UTF8, 0, ctx->host, -1, server_name,
                sizeof(server_name) / sizeof(server_name[0])) == 0) {
        DWORD code = GetLastError();
        log_code(ctx, code, "host name");
        set_error(ctx, EBISU_SOCK_ERROR_OTHER, (long)code);
        goto done;
    }

    /* The certificate's store holds the intermediates the server sent. */
    LPSTR usages[] = { szOID_PKIX_KP_SERVER_AUTH };
    CERT_CHAIN_PARA chain_para;
    memset(&chain_para, 0, sizeof(chain_para));
    chain_para.cbSize = sizeof(chain_para);
    chain_para.RequestedUsage.dwType = USAGE_MATCH_TYPE_AND;
    chain_para.RequestedUsage.Usage.cUsageIdentifier = 1;
    chain_para.RequestedUsage.Usage.rgpszUsageIdentifier = usages;
    /* Checked at the clock's time, or the lower bound it has of it. Without a
       clock, at the system's. */
    FILETIME at;
    FILETIME* at_ptr = NULL;
    bool time_exact = true;
    int64_t now = 0;
    if (ctx->clock != NULL) {
        time_exact = ebisu_clock_get_time(ctx->clock, &now);
        at = filetime_of(now);
        at_ptr = &at;
    }
    if (!CertGetCertificateChain(NULL, cert, at_ptr, cert->hCertStore,
                &chain_para, 0, NULL, &chain)) {
        DWORD code = GetLastError();
        log_code(ctx, code, "CertGetCertificateChain");
        set_error(ctx, EBISU_SOCK_ERROR_OTHER, (long)code);
        goto done;
    }

    SSL_EXTRA_CERT_CHAIN_POLICY_PARA ssl_para;
    memset(&ssl_para, 0, sizeof(ssl_para));
    ssl_para.cbSize = sizeof(ssl_para);
    ssl_para.dwAuthType = AUTHTYPE_SERVER;
    ssl_para.pwszServerName = server_name;
    /* An address is no name: the certificate has to be issued for it among
       its subjectAltNames of that kind, which no name of the same text is,
       and which is checked here, below, whatever the policy makes of an
       address for a name. */
    unsigned char address[16];
    DWORD address_length = 0;
    const bool is_address = host_is_address(ctx, address, &address_length);
    if (ctx->verify == EBISU_TLS_VERIFY_CHAIN || is_address) {
        ssl_para.fdwChecks = SECURITY_FLAG_IGNORE_CERT_CN_INVALID;
    }

    CERT_CHAIN_POLICY_PARA policy_para;
    memset(&policy_para, 0, sizeof(policy_para));
    policy_para.cbSize = sizeof(policy_para);
    policy_para.pvExtraPolicyPara = &ssl_para;

    /* While the clock has only a lower bound of the time, a certificate that
       is not valid yet cannot be told from one that is: it may simply have
       been issued after the bound. The policy then leaves the validity periods
       alone, and they are checked here for expiry only. */
    if (!time_exact) {
        policy_para.dwFlags = CERT_CHAIN_POLICY_IGNORE_NOT_TIME_VALID_FLAG;
        PCERT_SIMPLE_CHAIN simple = chain->rgpChain[0];
        for (DWORD i = 0; i < simple->cElement; ++i) {
            PCERT_INFO info = simple->rgpElement[i]->pCertContext->pCertInfo;
            if (ebisu_clock_check_validity(ctx->clock, seconds_of(info->NotBefore),
                        seconds_of(info->NotAfter)) == EBISU_VALIDITY_EXPIRED) {
                log_to(ctx->logger, EBISU_LOG_ERROR,
                        "server certificate for %s rejected: expired.", ctx->host);
                set_error(ctx, EBISU_SOCK_ERROR_VERIFY, (long)CERT_E_EXPIRED);
                goto done;
            }
        }
    }

    CERT_CHAIN_POLICY_STATUS policy_status;
    memset(&policy_status, 0, sizeof(policy_status));
    policy_status.cbSize = sizeof(policy_status);

    if (!CertVerifyCertificateChainPolicy(CERT_CHAIN_POLICY_SSL, chain,
                &policy_para, &policy_status)) {
        DWORD code = GetLastError();
        log_code(ctx, code, "CertVerifyCertificateChainPolicy");
        set_error(ctx, EBISU_SOCK_ERROR_OTHER, (long)code);
        goto done;
    }
    if (policy_status.dwError != 0) {
        log_code(ctx, policy_status.dwError, "server certificate for %s rejected",
                ctx->host);
        set_error(ctx, EBISU_SOCK_ERROR_VERIFY, (long)policy_status.dwError);
        /* A certificate not valid yet at a time the clock had as exact: more
           likely than one from the future, the time fell behind, the monotonic
           clock having stopped while the device slept and the server having
           renewed its certificate meanwhile. Forgotten, the time becomes a
           lower bound, the next connection goes through, and its response
           gives the clock the time again.

           Only if its dates are all it is refused for: one that no CA leads
           to, or for another host, says nothing of the time, as anyone can
           make a certificate of any dates. The policy gives one verdict, of
           the dates before the name, so it is asked again with the dates
           left alone. */
        if (ctx->clock != NULL && time_exact &&
                policy_status.dwError == (DWORD)CERT_E_EXPIRED) {
            bool not_yet = false;
            PCERT_SIMPLE_CHAIN simple = chain->rgpChain[0];
            for (DWORD i = 0; i < simple->cElement && !not_yet; ++i) {
                PCERT_INFO info = simple->rgpElement[i]->pCertContext->pCertInfo;
                not_yet = seconds_of(info->NotBefore) > now;
            }
            CERT_CHAIN_POLICY_STATUS undated;
            memset(&undated, 0, sizeof(undated));
            undated.cbSize = sizeof(undated);
            policy_para.dwFlags = CERT_CHAIN_POLICY_IGNORE_NOT_TIME_VALID_FLAG;
            if (not_yet &&
                    CertVerifyCertificateChainPolicy(CERT_CHAIN_POLICY_SSL, chain,
                        &policy_para, &undated) &&
                    undated.dwError == 0 &&
                    (!is_address || ctx->verify == EBISU_TLS_VERIFY_CHAIN ||
                        is_issued_for_address(cert, address, address_length))) {
                ebisu_clock_forget_time(ctx->clock);
            }
        }
        goto done;
    }
    if (is_address && ctx->verify != EBISU_TLS_VERIFY_CHAIN &&
            !is_issued_for_address(cert, address, address_length)) {
        log_code(ctx, (unsigned long)CERT_E_CN_NO_MATCH, "server certificate for %s rejected",
                ctx->host);
        set_error(ctx, EBISU_SOCK_ERROR_VERIFY, (long)CERT_E_CN_NO_MATCH);
        goto done;
    }
    result = 0;

done:
    if (chain != NULL) {
        CertFreeCertificateChain(chain);
    }
    CertFreeCertificateContext(cert);
    return result;
}

/* One credentials handle for every socket's connections, acquired by the
   first to connect and kept for as long as the process runs. Schannel
   resumes a TLS session only on a connection made with the credentials of
   the one that made the session, so with a handle of its own, as each
   connection had, none resumed. Every connection's credentials are the same,
   and verify_server_certificate() checks the server's certificate on every
   connection, resumed or not. Schannel bounds how long it keeps a session
   itself. */
static INIT_ONCE shared_cred_once = INIT_ONCE_STATIC_INIT;
static CRITICAL_SECTION shared_cred_lock;
static CredHandle shared_cred;
static int has_shared_cred = 0;

static BOOL CALLBACK init_shared_cred_lock(PINIT_ONCE once, PVOID param, PVOID* context)
{
    (void)once;
    (void)param;
    (void)context;
    InitializeCriticalSection(&shared_cred_lock);
    return TRUE;
}

/* The shared credentials in out_cred, acquired unless they have been, or why
   they couldn't be. A failure is tried again on the next connect. */
static SECURITY_STATUS get_shared_cred(CredHandle* out_cred)
{
    InitOnceExecuteOnce(&shared_cred_once, init_shared_cred_lock, NULL, NULL);
    EnterCriticalSection(&shared_cred_lock);
    SECURITY_STATUS status = SEC_E_OK;
    if (!has_shared_cred) {
        /* SCHANNEL_CRED, with which Schannel negotiates TLS 1.2 at most: TLS
           1.3 needs SCH_CREDENTIALS, which older versions of Windows do not
           have. And TLS 1.2 at the least, as the other ports have it,
           whatever older versions the system enables for clients: named, it
           is the only one offered. Manual validation, since
           verify_server_certificate() does it. */
        SCHANNEL_CRED cred_data;
        memset(&cred_data, 0, sizeof(cred_data));
        cred_data.dwVersion = SCHANNEL_CRED_VERSION;
        cred_data.dwFlags =
            SCH_CRED_MANUAL_CRED_VALIDATION |
            SCH_CRED_NO_DEFAULT_CREDS |
            SCH_USE_STRONG_CRYPTO;
        cred_data.grbitEnabledProtocols = SP_PROT_TLS1_2_CLIENT;
        status = AcquireCredentialsHandleA(
                NULL,
                (SEC_CHAR*)UNISP_NAME_A,
                SECPKG_CRED_OUTBOUND,
                NULL,
                &cred_data,
                NULL,
                NULL,
                &shared_cred,
                NULL);
        has_shared_cred = status == SEC_E_OK;
    }
    if (has_shared_cred) {
        *out_cred = shared_cred;
    }
    LeaveCriticalSection(&shared_cred_lock);
    return status;
}

static int tls_connect(ebisu_schannel_socket_t* ctx, uint16_t port)
{
    SECURITY_STATUS status = get_shared_cred(&ctx->cred);
    if (status != SEC_E_OK) {
        log_code(ctx, (unsigned long)status, "AcquireCredentialsHandle");
        set_error(ctx, EBISU_SOCK_ERROR_TLS, (long)status);
        return -1;
    }
    ctx->has_cred = 1;
    if (ctx->setup != NULL) {
        ebisu_socket_setup_info_t info;
        info.stage = EBISU_SOCKET_STAGE_TLS;
        info.host = ctx->host;
        info.port = port;
        info.native = &ctx->cred;
        info.address = NULL;
        info.address_size = 0;
        if (!ctx->setup(&info, ctx->setup_userdata)) {
            log_to(ctx->logger, EBISU_LOG_ERROR, "the setup refused the connection to %s.",
                    ctx->host);
            set_error(ctx, EBISU_SOCK_ERROR_SETUP, 0);
            return -1;
        }
    }

    ctx->recv_buf = (char*)malloc(TLS_MAX_RECORD_SIZE);
    if (ctx->recv_buf == NULL) {
        log_to(ctx->logger, EBISU_LOG_ERROR, "failed to allocate the receive buffer.");
        set_error(ctx, EBISU_SOCK_ERROR_OTHER, 0);
        return -1;
    }

    /* The handshake has the connect timeout too, from here. */
    ctx->handshake_start_ms = GetTickCount64();
    ctx->handshaking = handshake_seconds(ctx) > 0;
    int shaken = handshake(ctx);
    ctx->handshaking = 0;
    if (shaken != 0) {
        return -1;
    }
    if (ctx->verify != EBISU_TLS_VERIFY_NONE && verify_server_certificate(ctx) != 0) {
        return -1;
    }
#ifdef SSL_SESSION_RECONNECT
    SecPkgContext_SessionInfo session;
    memset(&session, 0, sizeof(session));
    if (QueryContextAttributesA(&ctx->ctxt, SECPKG_ATTR_SESSION_INFO, &session) == SEC_E_OK &&
            (session.dwFlags & SSL_SESSION_RECONNECT) != 0) {
        log_to(ctx->logger, EBISU_LOG_DEBUG, "resumed the TLS session with %s.", ctx->host);
    }
#endif

    status = QueryContextAttributesA(
            &ctx->ctxt, SECPKG_ATTR_STREAM_SIZES, &ctx->sizes);
    if (status != SEC_E_OK) {
        log_code(ctx, (unsigned long)status, "QueryContextAttributes(STREAM_SIZES)");
        set_error(ctx, EBISU_SOCK_ERROR_TLS, (long)status);
        return -1;
    }
    ctx->send_buf = (char*)malloc(ctx->sizes.cbHeader +
            ctx->sizes.cbMaximumMessage + ctx->sizes.cbTrailer);
    if (ctx->send_buf == NULL) {
        log_to(ctx->logger, EBISU_LOG_ERROR, "failed to allocate the send buffer.");
        set_error(ctx, EBISU_SOCK_ERROR_OTHER, 0);
        return -1;
    }
    if (ctx->verify == EBISU_TLS_VERIFY_NONE) {
        log_to(ctx->logger, EBISU_LOG_WARNING,
                "connected to %s without verifying its certificate.", ctx->host);
    }
    note_negotiated(ctx);
    return 0;
}

static ebisu_sock_code_t
    schannel_connect(ebisu_socket_t* self, const char* host,
            uint16_t port)
{
    ebisu_schannel_socket_t* ctx = EBISU_CONTAINER_OF(self, ebisu_schannel_socket_t, base);
    /* Neither khc nor kii connects again without closing first, but should
       that change, the old connection must not leak. */
    teardown(ctx);
    ctx->recv_timed_out = 0;

    size_t host_len = strlen(host);
    if (host_len >= sizeof(ctx->host)) {
        log_to(ctx->logger, EBISU_LOG_ERROR, "failed to look up a host name that long.");
        set_error(ctx, EBISU_SOCK_ERROR_DNS, 0);
        return EBISU_SOCK_FAIL;
    }
    memcpy(ctx->host, host, host_len + 1);

    ctx->socket = tcp_connect(ctx, port);
    if (ctx->socket == INVALID_SOCKET) {
        return EBISU_SOCK_FAIL;
    }
    /* Neither khc nor kii closes a connection that failed to open. */
    if (tls_connect(ctx, port) != 0) {
        teardown(ctx);
        return EBISU_SOCK_FAIL;
    }
    return EBISU_SOCK_OK;
}

static ebisu_sock_code_t
    schannel_send(ebisu_socket_t* self,
            const char* buffer,
            size_t length,
            size_t* out_sent_length)
{
    ebisu_schannel_socket_t* ctx = EBISU_CONTAINER_OF(self, ebisu_schannel_socket_t, base);
    *out_sent_length = 0;
    if (ctx->send_buf == NULL) {
        log_to(ctx->logger, EBISU_LOG_ERROR, "failed to send: not connected.");
        set_error(ctx, EBISU_SOCK_ERROR_OTHER, 0);
        return EBISU_SOCK_FAIL;
    }
    if (length == 0) {
        return EBISU_SOCK_OK;
    }

    /* One record at most. The caller sends the rest in further calls. */
    size_t data_len = length;
    if (data_len > ctx->sizes.cbMaximumMessage) {
        data_len = ctx->sizes.cbMaximumMessage;
    }
    char* header = ctx->send_buf;
    char* data = header + ctx->sizes.cbHeader;
    char* trailer = data + data_len;
    memcpy(data, buffer, data_len);

    SecBuffer buffers[4];
    SecBufferDesc desc;
    set_buffer(&buffers[0], SECBUFFER_STREAM_HEADER, header,
            ctx->sizes.cbHeader);
    set_buffer(&buffers[1], SECBUFFER_DATA, data, data_len);
    set_buffer(&buffers[2], SECBUFFER_STREAM_TRAILER, trailer,
            ctx->sizes.cbTrailer);
    set_buffer(&buffers[3], SECBUFFER_EMPTY, NULL, 0);
    set_buffer_desc(&desc, buffers, 4);
    SECURITY_STATUS status = EncryptMessage(&ctx->ctxt, 0, &desc, 0);
    if (status != SEC_E_OK) {
        log_code(ctx, (unsigned long)status, "EncryptMessage");
        set_error(ctx, EBISU_SOCK_ERROR_TLS, (long)status);
        return EBISU_SOCK_FAIL;
    }

    /* The trailer can come out shorter than cbTrailer. */
    size_t record_len = (size_t)buffers[0].cbBuffer + buffers[1].cbBuffer +
        buffers[2].cbBuffer;
    if (send_all(ctx, header, record_len) != 0) {
        return EBISU_SOCK_FAIL;
    }
    *out_sent_length = data_len;
    return EBISU_SOCK_OK;
}

/* Forgets the record decrypted last, once all of its plaintext has been
   returned, keeping whatever follows it in recv_buf. */
static void drop_record(ebisu_schannel_socket_t* ctx)
{
    memmove(ctx->recv_buf, ctx->recv_buf + ctx->record_len,
            ctx->recv_len - ctx->record_len);
    ctx->recv_len -= ctx->record_len;
    ctx->record_len = 0;
    ctx->plain = NULL;
    ctx->plain_len = 0;
}

/* Decrypts the record at the start of recv_buf, if all of it has arrived. */
static decrypt_result_t decrypt_record(ebisu_schannel_socket_t* ctx)
{
    /* The record's content type, from its header, as received. */
    const unsigned char content_type = (unsigned char)ctx->recv_buf[0];

    SecBuffer buffers[4];
    SecBufferDesc desc;
    set_buffer(&buffers[0], SECBUFFER_DATA, ctx->recv_buf, ctx->recv_len);
    set_buffer(&buffers[1], SECBUFFER_EMPTY, NULL, 0);
    set_buffer(&buffers[2], SECBUFFER_EMPTY, NULL, 0);
    set_buffer(&buffers[3], SECBUFFER_EMPTY, NULL, 0);
    set_buffer_desc(&desc, buffers, 4);
    SECURITY_STATUS status = DecryptMessage(&ctx->ctxt, &desc, 0, NULL);
    if (status == SEC_E_INCOMPLETE_MESSAGE) {
        return DECRYPT_INCOMPLETE;
    }
    if (status != SEC_E_OK && status != SEC_I_CONTEXT_EXPIRED &&
            status != SEC_I_RENEGOTIATE) {
        log_code(ctx, (unsigned long)status, "DecryptMessage");
        set_error(ctx, EBISU_SOCK_ERROR_TLS, (long)status);
        return DECRYPT_ERROR;
    }

    /* The plaintext is somewhere inside the record, and the record is
       followed by the EXTRA bytes, if any. */
    size_t extra = 0;
    ctx->plain = NULL;
    ctx->plain_len = 0;
    for (int i = 0; i < 4; ++i) {
        if (buffers[i].BufferType == SECBUFFER_DATA) {
            ctx->plain = (char*)buffers[i].pvBuffer;
            ctx->plain_len = buffers[i].cbBuffer;
        } else if (buffers[i].BufferType == SECBUFFER_EXTRA) {
            extra = buffers[i].cbBuffer;
        }
    }
    ctx->record_len = ctx->recv_len - extra;

    /* close_notify, after which nothing counts. Schannel says so with
       SEC_I_CONTEXT_EXPIRED. Wine's says SEC_E_OK, with no data, as for an
       empty record; but the record was an alert, and any other alert would
       have failed. In TLS 1.3 every record has the application data type in
       its header, but wine does not negotiate TLS 1.3, and Schannel does not
       with SCHANNEL_CRED. */
    if (status == SEC_I_CONTEXT_EXPIRED ||
            (status == SEC_E_OK && ctx->plain_len == 0 &&
             content_type == TLS_CONTENT_TYPE_ALERT)) {
        ctx->plain_len = 0;
        return DECRYPT_CLOSED;
    }
    if (status == SEC_I_RENEGOTIATE) {
        /* A TLS 1.2 server asking for a new handshake, which TLS 1.3 has done
           away with. This socket does not renegotiate, and wine's Schannel
           could not test it if it did: it does not write the ClientHello
           until the server has sent something more. */
        log_to(ctx->logger, EBISU_LOG_ERROR,
                "the server asked to renegotiate, which this socket does not support.");
        set_error(ctx, EBISU_SOCK_ERROR_TLS, (long)status);
        return DECRYPT_ERROR;
    }
    if (ctx->plain_len == 0) {
        drop_record(ctx);
    }
    return DECRYPT_OK;
}

static ebisu_sock_code_t
    schannel_recv(ebisu_socket_t* self,
            char* buffer,
            size_t length_to_read,
            size_t* out_actual_length)
{
    ebisu_schannel_socket_t* ctx = EBISU_CONTAINER_OF(self, ebisu_schannel_socket_t, base);
    *out_actual_length = 0;
    ctx->recv_timed_out = 0;
    if (ctx->recv_buf == NULL) {
        log_to(ctx->logger, EBISU_LOG_ERROR, "failed to receive: not connected.");
        set_error(ctx, EBISU_SOCK_ERROR_OTHER, 0);
        return EBISU_SOCK_FAIL;
    }
    /* A failure schannel_recv_wait() came to first, its error set then. */
    if (ctx->kept_failure) {
        ctx->kept_failure = 0;
        return EBISU_SOCK_FAIL;
    }

    for (;;) {
        /* Plaintext left from a record decrypted before. */
        if (ctx->plain_len > 0) {
            size_t len = length_to_read;
            if (len > ctx->plain_len) {
                len = ctx->plain_len;
            }
            memcpy(buffer, ctx->plain, len);
            ctx->plain += len;
            ctx->plain_len -= len;
            if (ctx->plain_len == 0) {
                drop_record(ctx);
            }
            *out_actual_length = len;
            return EBISU_SOCK_OK;
        }

        /* The end of the stream, 0 bytes, for this and any later call. */
        if (ctx->peer_closed) {
            return EBISU_SOCK_OK;
        }

        if (ctx->recv_len > 0) {
            decrypt_result_t decrypted = decrypt_record(ctx);
            if (decrypted == DECRYPT_OK) {
                continue;
            } else if (decrypted == DECRYPT_CLOSED) {
                ctx->peer_closed = 1;
                continue;
            } else if (decrypted == DECRYPT_ERROR) {
                return EBISU_SOCK_FAIL;
            }
            /* DECRYPT_INCOMPLETE: the rest of the record is to come. */
        }

        read_result_t read = read_some(ctx);
        if (read == READ_TIMEOUT) {
            ctx->recv_timed_out = 1;
            return EBISU_SOCK_FAIL;
        } else if (read == READ_EOF) {
            /* A server that answers "Connection: close" may end the TCP
               stream without a close_notify, which is an ordinary end of the
               stream, unless it ends in the middle of a record. */
            if (ctx->recv_len == 0) {
                ctx->peer_closed = 1;
                return EBISU_SOCK_OK;
            }
            log_to(ctx->logger, EBISU_LOG_ERROR,
                    "connection closed in the middle of a TLS record.");
            return EBISU_SOCK_FAIL;
        } else if (read == READ_ERROR) {
            return EBISU_SOCK_FAIL;
        }
    }
}

/* schannel_recv() returns EBISU_SOCK_FAIL both when nothing arrives within
   to_recv and when the connection fails, and says which in recv_timed_out. A
   timeout leaves the connection usable: read_some() never started a recv()
   for it, and any part of a record that did arrive is kept. */
static bool
    schannel_recv_timed_out(ebisu_socket_t* self)
{
    ebisu_schannel_socket_t* ctx = EBISU_CONTAINER_OF(self, ebisu_schannel_socket_t, base);
    return ctx->recv_timed_out != 0;
}

static ebisu_sock_error_t
    schannel_last_error(ebisu_socket_t* self, long* out_detail)
{
    ebisu_schannel_socket_t* ctx = EBISU_CONTAINER_OF(self, ebisu_schannel_socket_t, base);
    *out_detail = ctx->error_detail;
    return ctx->error;
}

/* Whether schannel_recv() would return without waiting: with plaintext left
   from a record, the end of the stream, or a failure. What has arrived is
   decrypted, and what the socket has read once select() sees it, which never
   blocks: a record that carries no data, or the start of one, is no data yet,
   and the wait goes on for what is left of timeout_ms. They counted as data,
   and schannel_recv() then waited for the rest. The end of the stream it
   comes to, and a failure, are kept for schannel_recv(). A failure of
   select(), or no connection, is for schannel_recv() to report. */
static bool
    schannel_recv_wait(ebisu_socket_t* self, uint32_t timeout_ms)
{
    ebisu_schannel_socket_t* ctx = EBISU_CONTAINER_OF(self, ebisu_schannel_socket_t, base);
    if (ctx->recv_buf == NULL || ctx->plain_len > 0 || ctx->peer_closed ||
            ctx->kept_failure) {
        return true;
    }
    const ULONGLONG start_ms = GetTickCount64();
    for (;;) {
        if (ctx->recv_len > 0) {
            decrypt_result_t decrypted = decrypt_record(ctx);
            if (decrypted == DECRYPT_OK) {
                if (ctx->plain_len > 0) {
                    return true;
                }
                /* A record without data, dropped: the next may have some. */
                continue;
            }
            if (decrypted == DECRYPT_CLOSED) {
                ctx->peer_closed = 1;
                return true;
            }
            if (decrypted == DECRYPT_ERROR) {
                ctx->kept_failure = 1;
                return true;
            }
            /* DECRYPT_INCOMPLETE: the rest of the record is to come. */
        }
        const ULONGLONG gone_ms = GetTickCount64() - start_ms;
        const ULONGLONG left_ms = gone_ms >= timeout_ms ? 0 : timeout_ms - gone_ms;
        fd_set readable;
        FD_ZERO(&readable);
        FD_SET(ctx->socket, &readable);
        struct timeval timeout;
        timeout.tv_sec = (long)(left_ms / 1000);
        timeout.tv_usec = (long)(left_ms % 1000) * 1000;
        /* Winsock ignores the first argument. */
        int ready = select(0, &readable, NULL, NULL, &timeout);
        if (ready == 0) {
            return false;
        }
        if (ready == SOCKET_ERROR) {
            return true;
        }
        read_result_t read = read_ready(ctx);
        if (read == READ_EOF) {
            /* As schannel_recv() takes it. */
            if (ctx->recv_len == 0) {
                ctx->peer_closed = 1;
            } else {
                log_to(ctx->logger, EBISU_LOG_ERROR,
                        "connection closed in the middle of a TLS record.");
                ctx->kept_failure = 1;
            }
            return true;
        }
        if (read == READ_ERROR) {
            ctx->kept_failure = 1;
            return true;
        }
    }
}

/* Sends close_notify. Fails only if Schannel cannot make one. Not being able
   to send it is the normal outcome when the peer has closed the connection
   already, as a server answering "Connection: close" does, and harmless when
   the connection is being torn down anyway. */
static int send_close_notify(ebisu_schannel_socket_t* ctx)
{
    DWORD type = SCHANNEL_SHUTDOWN;
    SecBuffer in[1];
    SecBufferDesc in_desc;
    set_buffer(&in[0], SECBUFFER_TOKEN, &type, sizeof(type));
    set_buffer_desc(&in_desc, in, 1);
    SECURITY_STATUS status = ApplyControlToken(&ctx->ctxt, &in_desc);
    if (status != SEC_E_OK) {
        log_code(ctx, (unsigned long)status, "ApplyControlToken(SCHANNEL_SHUTDOWN)");
        set_error(ctx, EBISU_SOCK_ERROR_TLS, (long)status);
        return -1;
    }

    SecBuffer out[1];
    SecBufferDesc out_desc;
    set_buffer(&out[0], SECBUFFER_TOKEN, NULL, 0);
    set_buffer_desc(&out_desc, out, 1);
    ULONG attrs = 0;
    status = InitializeSecurityContextA(
            &ctx->cred,
            &ctx->ctxt,
            NULL,
            isc_flags,
            0,
            0,
            NULL,
            0,
            &ctx->ctxt,
            &out_desc,
            &attrs,
            NULL);
    if (out[0].pvBuffer != NULL) {
        if (out[0].cbBuffer > 0) {
            /* A few dozen bytes, which one send() takes whole. */
            send(ctx->socket, (const char*)out[0].pvBuffer,
                    (int)out[0].cbBuffer, 0);
        }
        FreeContextBuffer(out[0].pvBuffer);
    }
    if (FAILED(status)) {
        log_code(ctx, (unsigned long)status, "failed to make close_notify");
        set_error(ctx, EBISU_SOCK_ERROR_TLS, (long)status);
        return -1;
    }
    return 0;
}

static ebisu_sock_code_t
    schannel_close(ebisu_socket_t* self)
{
    ebisu_schannel_socket_t* ctx = EBISU_CONTAINER_OF(self, ebisu_schannel_socket_t, base);
    int ok = 1;
    if (ctx->has_ctxt && ctx->send_buf != NULL) {
        ok = send_close_notify(ctx) == 0;
    }
    teardown(ctx);
    if (!ok) {
        return EBISU_SOCK_FAIL;
    }
    return EBISU_SOCK_OK;
}
