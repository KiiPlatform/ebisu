#include "catch_amalgamated.hpp"
#include "ebisu_openssl.h"
#include "ebisu_posix.h"
#include "ebisu_server_clock.h"
#include "test_callbacks.h"
#include "test_sockets.h"
#include "test_x509.h"

#include <openssl/err.h>
#include <openssl/pem.h>
#include <openssl/rsa.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>
#include <netdb.h>
#include <stdarg.h>
#include <dlfcn.h>
#include <pthread.h>
#include <atomic>

namespace {

using test_x509::certificate_pin;
using test_x509::der_of;
using test_x509::pem_of;
using test_x509::public_key_pin;

EVP_PKEY* generate_key()
{
    EVP_PKEY* key = nullptr;
    EVP_PKEY_CTX* ctx = EVP_PKEY_CTX_new_id(EVP_PKEY_RSA, nullptr);
    REQUIRE( EVP_PKEY_keygen_init(ctx) == 1 );
    REQUIRE( EVP_PKEY_CTX_set_rsa_keygen_bits(ctx, 2048) == 1 );
    REQUIRE( EVP_PKEY_keygen(ctx, &key) == 1 );
    EVP_PKEY_CTX_free(ctx);
    return key;
}

// Valid from from seconds from now, until to seconds from now.
// For localhost, in its subjectAltName as well as its commonName, unless
// alt_name is false: OpenSSL 4.1 and later match a host against the first
// alone. With alt_names, for those in its subjectAltName instead.
X509* issue_certificate(EVP_PKEY* key, long from = 0, long to = 3600, bool alt_name = true,
        const char* alt_names = "DNS:localhost")
{
    X509* cert = X509_new();
    REQUIRE( X509_set_version(cert, 2) == 1 );
    ASN1_INTEGER_set(X509_get_serialNumber(cert), 1);
    X509_gmtime_adj(X509_get_notBefore(cert), from);
    X509_gmtime_adj(X509_get_notAfter(cert), to);
    X509_set_pubkey(cert, key);
    // A name of its own, which X509_set_subject_name() copies: OpenSSL 4
    // gives the certificate's as const.
    X509_NAME* name = X509_NAME_new();
    REQUIRE( X509_NAME_add_entry_by_txt(name, "CN", MBSTRING_ASC,
            (const unsigned char*)"localhost", -1, -1, 0) == 1 );
    REQUIRE( X509_set_subject_name(cert, name) == 1 );
    REQUIRE( X509_set_issuer_name(cert, name) == 1 );
    X509_NAME_free(name);
    if (alt_name) {
        X509V3_CTX ctx;
        X509V3_set_ctx_nodb(&ctx);
        X509V3_set_ctx(&ctx, cert, cert, nullptr, nullptr, 0);
        X509_EXTENSION* san = X509V3_EXT_conf_nid(nullptr, &ctx, NID_subject_alt_name,
                const_cast<char*>(alt_names));
        REQUIRE( san != nullptr );
        REQUIRE( X509_add_ext(cert, san, -1) == 1 );
        X509_EXTENSION_free(san);
    }
    REQUIRE( X509_sign(cert, key, EVP_sha256()) > 0 );
    return cert;
}

// The server's key and its certificate for localhost, self-signed. Generating
// the key is slow, under valgrind above all, so the tests share one.
EVP_PKEY* server_key()
{
    static EVP_PKEY* key = generate_key();
    return key;
}

X509* server_certificate()
{
    static X509* cert = issue_certificate(server_key());
    return cert;
}

// A TLS connection over a socketpair: platform's OpenSSL port at one end, as
// the socket's connect would have left them, and the test at the other.
struct Connection {
    ebisu_openssl_socket_t client;
    // The client's, which the socket's connect would have shared with others.
    SSL_CTX* client_ctx;
    SSL_CTX* server_ctx;
    SSL* server;
    int server_fd;
    bool client_closed;

    // Over TCP on the loopback rather than a socketpair, for a transport that
    // can be reset.
    explicit Connection(bool tcp = false) : client_closed(false) {
        // As the sample does: writes go to a peer that has gone.
        signal(SIGPIPE, SIG_IGN);
        // As the socket's connect does, which these tests don't go through.
        // Through the port, which with OpenSSL 1.0.2 also sets the locking
        // callbacks: without them, the handshake below, on two threads at
        // once, races in OpenSSL's shared state.
        ebisu_openssl_tls_t tls;
        REQUIRE( ebisu_openssl_tls_init(&tls, nullptr, nullptr, nullptr) );
        ebisu_openssl_tls_free(&tls);

        EVP_PKEY* key = server_key();
        X509* cert = server_certificate();

        int fds[2];
        if (tcp) {
            tcp_pair(fds);
        } else {
            REQUIRE( socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0 );
        }
        server_fd = fds[0];

        server_ctx = SSL_CTX_new(SSLv23_server_method());
        REQUIRE( SSL_CTX_use_certificate(server_ctx, cert) == 1 );
        REQUIRE( SSL_CTX_use_PrivateKey(server_ctx, key) == 1 );
        server = SSL_new(server_ctx);
        SSL_set_fd(server, server_fd);

        ebisu_openssl_socket_init(&client, 0, 0);
        client.socket = fds[1];
        client_ctx = SSL_CTX_new(SSLv23_client_method());
#ifdef SSL_OP_IGNORE_UNEXPECTED_EOF
        // As the socket's connect has it.
        SSL_CTX_set_options(client_ctx, SSL_OP_IGNORE_UNEXPECTED_EOF);
#endif
        client.ssl = SSL_new(client_ctx);
        SSL_set_fd(client.ssl, client.socket);

        std::thread accepting([this] { SSL_accept(server); });
        int connected = SSL_connect(client.ssl);
        accepting.join();
        REQUIRE( connected == 1 );

        struct timeval timeout = { 0, 100 * 1000 };
        REQUIRE( setsockopt(client.socket, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) == 0 );
        ERR_clear_error();
    }

    ~Connection() {
        if (!client_closed) {
            client.base.ops->close(&client.base);
        }
        SSL_CTX_free(client_ctx);
        SSL_free(server);
        SSL_CTX_free(server_ctx);
        if (server_fd >= 0) {
            close(server_fd);
        }
    }

    // The transport goes, with no close_notify.
    void close_server_socket() {
        close(server_fd);
        server_fd = -1;
    }

    // The transport is reset, as by a server that closes with what the
    // client sent unread: a TCP connection only. False where SO_LINGER can't
    // be set, as under qemu-arm's emulation of Linux, which doesn't have it.
    bool reset_server_socket() {
        struct linger l = { 1, 0 };
        if (setsockopt(server_fd, SOL_SOCKET, SO_LINGER, &l, sizeof(l)) != 0) {
            return false;
        }
        close_server_socket();
        return true;
    }

    // Bytes on the transport that aren't the server's TLS: a record of
    // application data that doesn't decrypt.
    void send_garbage() {
        const unsigned char record[] = { 0x17, 0x03, 0x03, 0x00, 0x20,
            1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16,
            17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32 };
        REQUIRE( write(server_fd, record, sizeof(record)) == (ssize_t)sizeof(record) );
    }

    // A connected pair of TCP sockets on the loopback: the server's first.
    static void tcp_pair(int fds[2]) {
        int listening = socket(AF_INET, SOCK_STREAM, 0);
        REQUIRE( listening >= 0 );
        struct sockaddr_in addr;
        memset(&addr, 0, sizeof(addr));
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        REQUIRE( bind(listening, (struct sockaddr*)&addr, sizeof(addr)) == 0 );
        REQUIRE( listen(listening, 1) == 0 );
        socklen_t size = sizeof(addr);
        REQUIRE( getsockname(listening, (struct sockaddr*)&addr, &size) == 0 );
        fds[1] = socket(AF_INET, SOCK_STREAM, 0);
        REQUIRE( fds[1] >= 0 );
        REQUIRE( connect(fds[1], (struct sockaddr*)&addr, sizeof(addr)) == 0 );
        fds[0] = accept(listening, nullptr, nullptr);
        REQUIRE( fds[0] >= 0 );
        close(listening);
    }

    ebisu_sock_code_t close_client() {
        client_closed = true;
        return client.base.ops->close(&client.base);
    }
};

// A failure earlier on the thread, as of a connection that didn't work out,
// leaves its entries in the thread's error queue. Not a system call's, which
// SSL_get_error() would take for SSL_ERROR_SYSCALL, and go on to look at errno.
void leave_an_error_in_the_queue()
{
    const unsigned char not_a_certificate[] = { 0xff, 0xff, 0xff, 0xff };
    const unsigned char* pos = not_a_certificate;
    REQUIRE( d2i_X509(nullptr, &pos, sizeof(not_a_certificate)) == nullptr );
    REQUIRE( ERR_peek_error() != 0 );
}

}

// The push task waits for a message with this timeout, over and over: a
// timeout taken for a failure has it drop a connection nothing is wrong with.
TEST_CASE( "The OpenSSL socket's recv times out whatever an earlier failure left behind" ) {
    Connection c;
    leave_an_error_in_the_queue();

    char buffer[16];
    size_t received = 0;
    CHECK( c.client.base.ops->recv(&c.client.base, buffer, sizeof(buffer), &received) == EBISU_SOCK_FAIL );
    CHECK( received == 0 );
    CHECK( c.client.base.ops->recv_timed_out(&c.client.base) == true );
    CHECK( c.client.ssl_failed == false );

    // And the connection is as good as it was.
    REQUIRE( SSL_write(c.server, "hello", 5) == 5 );
    CHECK( c.client.base.ops->recv(&c.client.base, buffer, sizeof(buffer), &received) == EBISU_SOCK_OK );
    CHECK( received == 5 );
}

TEST_CASE( "The OpenSSL socket's recv takes a close_notify for the end of the stream" ) {
    Connection c;
    leave_an_error_in_the_queue();
    SSL_shutdown(c.server);

    char buffer[16];
    size_t received = 1;
    CHECK( c.client.base.ops->recv(&c.client.base, buffer, sizeof(buffer), &received) == EBISU_SOCK_OK );
    CHECK( received == 0 );
    CHECK( c.close_client() == EBISU_SOCK_OK );
}

// Servers answering "Connection: close" do this. errno is whatever the last
// call to fail on this thread left there, until SSL_read() has run.
TEST_CASE( "The OpenSSL socket's recv takes a closed transport for the end of the stream" ) {
    Connection c;
    c.close_server_socket();
    leave_an_error_in_the_queue();
    errno = EIO;

    char buffer[16];
    size_t received = 1;
    CHECK( c.client.base.ops->recv(&c.client.base, buffer, sizeof(buffer), &received) == EBISU_SOCK_OK );
    CHECK( received == 0 );
    // And stays the end, which a send then finds closed: before OpenSSL 3,
    // which reads it as SSL_ERROR_SYSCALL, without asking OpenSSL again.
    received = 1;
    CHECK( c.client.base.ops->recv(&c.client.base, buffer, sizeof(buffer), &received) == EBISU_SOCK_OK );
    CHECK( received == 0 );
    size_t sent = 0;
    CHECK( c.client.base.ops->send(&c.client.base, "x", 1, &sent) == EBISU_SOCK_FAIL );
    long detail = -1;
    CHECK( c.client.base.ops->last_error(&c.client.base, &detail) == EBISU_SOCK_ERROR_CLOSED );
    CHECK( c.close_client() == EBISU_SOCK_OK );
}

// The MQTT task waits with it for a packet a little at a time, so that a
// message given meanwhile is sent soon.
TEST_CASE( "The OpenSSL socket's recv_wait waits for something for recv to return" ) {
    Connection c;
    ebisu_socket_t* sock = &c.client.base;
    char buffer[16];
    size_t received = 0;
    // What a TLS 1.3 server sends after the handshake, which is no data: recv
    // reads it, and times out.
    CHECK( sock->ops->recv(sock, buffer, sizeof(buffer), &received) == EBISU_SOCK_FAIL );
    REQUIRE( sock->ops->recv_timed_out(sock) );

    SECTION("for its timeout, with nothing arriving, which leaves the connection as it was") {
        const auto start = std::chrono::steady_clock::now();
        CHECK( sock->ops->recv_wait(sock, 300) == false );
        const auto waited = std::chrono::steady_clock::now() - start;
        CHECK( waited >= std::chrono::milliseconds(290) );
        CHECK( waited < std::chrono::milliseconds(2000) );

        REQUIRE( SSL_write(c.server, "hello", 5) == 5 );
        CHECK( sock->ops->recv_wait(sock, 10000) == true );
        CHECK( sock->ops->recv(sock, buffer, sizeof(buffer), &received) == EBISU_SOCK_OK );
        CHECK( std::string(buffer, received) == "hello" );
    }

    SECTION("not for what it has decrypted and recv hasn't returned, which the socket no longer has") {
        REQUIRE( SSL_write(c.server, "hello", 5) == 5 );
        CHECK( sock->ops->recv(sock, buffer, 2, &received) == EBISU_SOCK_OK );
        CHECK( received == 2 );
        CHECK( sock->ops->recv_wait(sock, 0) == true );
        CHECK( sock->ops->recv(sock, buffer, sizeof(buffer), &received) == EBISU_SOCK_OK );
        CHECK( std::string(buffer, received) == "llo" );
    }

    SECTION("not for the end of the stream") {
        SSL_shutdown(c.server);
        CHECK( sock->ops->recv_wait(sock, 10000) == true );
        received = 1;
        CHECK( sock->ops->recv(sock, buffer, sizeof(buffer), &received) == EBISU_SOCK_OK );
        CHECK( received == 0 );
    }

    SECTION("not for a transport that closed") {
        c.close_server_socket();
        CHECK( sock->ops->recv_wait(sock, 10000) == true );
        received = 1;
        CHECK( sock->ops->recv(sock, buffer, sizeof(buffer), &received) == EBISU_SOCK_OK );
        CHECK( received == 0 );
    }
}

// recv_wait reads ahead of recv, so it comes to the end of the stream or a
// failure first. recv returns what reading it would have: a second read after
// a reset reads the end of the stream, which a body that ends with the
// connection takes for its end.
TEST_CASE( "The OpenSSL socket's recv returns what its recv_wait came to first" ) {
    char buffer[16];
    size_t received = 1;

    SECTION("a record that doesn't decrypt") {
        Connection c;
        ebisu_socket_t* sock = &c.client.base;
        c.send_garbage();
        CHECK( sock->ops->recv_wait(sock, 10000) == true );
        CHECK( sock->ops->recv(sock, buffer, sizeof(buffer), &received) == EBISU_SOCK_FAIL );
        CHECK( received == 0 );
        long detail = 0;
        CHECK( sock->ops->last_error(sock, &detail) == EBISU_SOCK_ERROR_TLS );
        CHECK( sock->ops->recv_timed_out(sock) == false );
    }

    SECTION("a reset") {
        Connection c(true);
        ebisu_socket_t* sock = &c.client.base;
        // Something of the client's for the server not to read: a reset
        // rather than a close.
        REQUIRE( sock->ops->send != nullptr );
        size_t sent = 0;
        REQUIRE( sock->ops->send(sock, "x", 1, &sent) == EBISU_SOCK_OK );
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        if (!c.reset_server_socket()) {
            SKIP( "SO_LINGER can't be set here: no reset to check" );
        }
        CHECK( sock->ops->recv_wait(sock, 10000) == true );
        CHECK( sock->ops->recv(sock, buffer, sizeof(buffer), &received) == EBISU_SOCK_FAIL );
        CHECK( received == 0 );
        long detail = 0;
        CHECK( sock->ops->last_error(sock, &detail) == EBISU_SOCK_ERROR_CLOSED );
        CHECK( detail == ECONNRESET );
        CHECK( sock->ops->recv_timed_out(sock) == false );
    }
}

// OpenSSL's documentation says SSL_shutdown() must not be called after this,
// and when it is, it fails.
TEST_CASE( "A connection that failed is closed without SSL_shutdown" ) {
    Connection c;
    const char not_a_record[] = "this is no TLS record, by a long way";
    REQUIRE( write(c.server_fd, not_a_record, sizeof(not_a_record)) > 0 );

    char buffer[16];
    size_t received = 0;
    CHECK( c.client.base.ops->recv(&c.client.base, buffer, sizeof(buffer), &received) == EBISU_SOCK_FAIL );
    CHECK( c.client.base.ops->recv_timed_out(&c.client.base) == false );
    CHECK( c.client.ssl_failed == true );
    CHECK( c.close_client() == EBISU_SOCK_OK );
}

// The end of the stream recv_wait came to, without a close_notify, which a send
// then finds closed: before OpenSSL 3, which reads it as SSL_ERROR_SYSCALL,
// without asking OpenSSL again. From 3.0 on, the first send may still go.
TEST_CASE( "The OpenSSL socket's send after recv_wait came to the end of the stream fails as closed" ) {
    Connection c;
    ebisu_socket_t* sock = &c.client.base;
    c.close_server_socket();
    REQUIRE( sock->ops->recv_wait(sock, 10000) );
    size_t sent = 0;
    ebisu_sock_code_t res = EBISU_SOCK_OK;
    for (int i = 0; i < 2 && res == EBISU_SOCK_OK; ++i) {
        res = sock->ops->send(sock, "x", 1, &sent);
    }
    CHECK( res == EBISU_SOCK_FAIL );
    long detail = -1;
    CHECK( sock->ops->last_error(sock, &detail) == EBISU_SOCK_ERROR_CLOSED );
    CHECK( c.close_client() == EBISU_SOCK_OK );
}

// What recv_wait came to is what the connection came to: a send before the
// recv that returns it fails as it does, without asking OpenSSL again.
TEST_CASE( "The OpenSSL socket's send after recv_wait came to a failure fails as it did" ) {
    Connection c(true);
    ebisu_socket_t* sock = &c.client.base;
    if (!c.reset_server_socket()) {
        SKIP( "SO_LINGER can't be set here: no reset to check" );
    }
    REQUIRE( sock->ops->recv_wait(sock, 10000) );
    const char data[] = "hello";
    size_t sent = 0;
    CHECK( sock->ops->send(sock, data, sizeof(data), &sent) == EBISU_SOCK_FAIL );
    long detail = 0;
    CHECK( sock->ops->last_error(sock, &detail) == EBISU_SOCK_ERROR_CLOSED );
    CHECK( detail == ECONNRESET );
    char buffer[16];
    size_t received = 0;
    CHECK( sock->ops->recv(sock, buffer, sizeof(buffer), &received) == EBISU_SOCK_FAIL );
    CHECK( sock->ops->last_error(sock, &detail) == EBISU_SOCK_ERROR_CLOSED );
    CHECK( detail == ECONNRESET );
    CHECK( c.close_client() == EBISU_SOCK_OK );
}

TEST_CASE( "The OpenSSL socket's send reports a connection that has gone" ) {
    Connection c;
    c.close_server_socket();

    // The first may fit in the socket's buffer, on the way to no one.
    const char data[] = "hello";
    size_t sent = 0;
    ebisu_sock_code_t res = EBISU_SOCK_OK;
    for (int i = 0; i < 2 && res == EBISU_SOCK_OK; ++i) {
        res = c.client.base.ops->send(&c.client.base, data, sizeof(data), &sent);
    }
    CHECK( res == EBISU_SOCK_FAIL );
    CHECK( c.client.ssl_failed == true );
    long detail = 0;
    const ebisu_sock_error_t gone = c.client.base.ops->last_error(&c.client.base, &detail);
    CHECK( gone == EBISU_SOCK_ERROR_CLOSED );
    const long gone_detail = detail;

    // OpenSSL takes no more of the connection, which OpenSSL 4 says is TLS's
    // failure: each operation after it fails as the first did.
    CHECK( c.client.base.ops->send(&c.client.base, data, sizeof(data), &sent) ==
            EBISU_SOCK_FAIL );
    CHECK( c.client.base.ops->last_error(&c.client.base, &detail) == gone );
    CHECK( detail == gone_detail );
    CHECK( c.client.base.ops->recv_wait(&c.client.base, 0) );
    char buffer[16];
    size_t received = 0;
    CHECK( c.client.base.ops->recv(&c.client.base, buffer, sizeof(buffer), &received) ==
            EBISU_SOCK_FAIL );
    CHECK( c.client.base.ops->last_error(&c.client.base, &detail) == gone );
    CHECK( detail == gone_detail );
    CHECK( c.close_client() == EBISU_SOCK_OK );
}

namespace {

volatile sig_atomic_t sigpipes_delivered = 0;

void count_sigpipe(int) { sigpipes_delivered = sigpipes_delivered + 1; }

// SIGPIPE as an application that does nothing about it has it, but counted
// rather than the end of the process; as the fixture left it, afterwards.
struct CountingSigpipe {
    CountingSigpipe() {
        sigpipes_delivered = 0;
        signal(SIGPIPE, count_sigpipe);
    }
    ~CountingSigpipe() { signal(SIGPIPE, SIG_IGN); }
};

bool sigpipe_pending()
{
    sigset_t pending;
    REQUIRE( sigpending(&pending) == 0 );
    return sigismember(&pending, SIGPIPE) == 1;
}

// A send to the peer that has gone, which fails.
void send_to_no_one(Connection& c)
{
    const char data[] = "hello";
    size_t sent = 0;
    ebisu_sock_code_t res = EBISU_SOCK_OK;
    for (int i = 0; i < 2 && res == EBISU_SOCK_OK; ++i) {
        res = c.client.base.ops->send(&c.client.base, data, sizeof(data), &sent);
    }
    REQUIRE( res == EBISU_SOCK_FAIL );
}

}

// OpenSSL writes with write(), which raises SIGPIPE on a peer that has gone:
// by default the end of the process.
TEST_CASE( "The OpenSSL socket raises no SIGPIPE on a peer that has gone" ) {
    Connection c;
    CountingSigpipe counting;
    c.close_server_socket();

    SECTION("from a send") {
        send_to_no_one(c);
        CHECK( sigpipes_delivered == 0 );
        CHECK_FALSE( sigpipe_pending() );
        long detail = 0;
        CHECK( c.client.base.ops->last_error(&c.client.base, &detail) == EBISU_SOCK_ERROR_CLOSED );
        CHECK( detail == EPIPE );
        // And the thread's mask is as it was: SIGPIPE not blocked.
        sigset_t mask;
        REQUIRE( pthread_sigmask(SIG_SETMASK, nullptr, &mask) == 0 );
        CHECK( sigismember(&mask, SIGPIPE) == 0 );
    }

    SECTION("from a close, whose close_notify goes to no one") {
        CHECK( c.close_client() == EBISU_SOCK_OK );
        CHECK( sigpipes_delivered == 0 );
        CHECK_FALSE( sigpipe_pending() );
    }

    SECTION("nor leaves one pending for an application that blocks it") {
        sigset_t sigpipe, old_mask;
        sigemptyset(&sigpipe);
        sigaddset(&sigpipe, SIGPIPE);
        REQUIRE( pthread_sigmask(SIG_BLOCK, &sigpipe, &old_mask) == 0 );
        send_to_no_one(c);
        CHECK_FALSE( sigpipe_pending() );
        // The mask is the application's still.
        sigset_t now_mask;
        REQUIRE( pthread_sigmask(SIG_SETMASK, &old_mask, &now_mask) == 0 );
        CHECK( sigismember(&now_mask, SIGPIPE) == 1 );
        CHECK( sigpipes_delivered == 0 );
    }

    SECTION("and leaves one that was pending before, which isn't its own") {
        sigset_t sigpipe, old_mask;
        sigemptyset(&sigpipe);
        sigaddset(&sigpipe, SIGPIPE);
        REQUIRE( pthread_sigmask(SIG_BLOCK, &sigpipe, &old_mask) == 0 );
        REQUIRE( pthread_kill(pthread_self(), SIGPIPE) == 0 );
        REQUIRE( sigpipe_pending() );
        send_to_no_one(c);
        CHECK( sigpipe_pending() );
        CHECK( sigpipes_delivered == 0 );
        // Unblocked, the application's own is delivered to it.
        REQUIRE( pthread_sigmask(SIG_SETMASK, &old_mask, nullptr) == 0 );
        CHECK( sigpipes_delivered == 1 );
    }
}

// The first attempt failing must not be held against the next.
TEST_CASE( "The OpenSSL socket's send sends with an earlier failure left behind" ) {
    Connection c;
    leave_an_error_in_the_queue();

    size_t sent = 0;
    CHECK( c.client.base.ops->send(&c.client.base, "hello", 5, &sent) == EBISU_SOCK_OK );
    CHECK( sent == 5 );
    char buffer[16];
    CHECK( SSL_read(c.server, buffer, sizeof(buffer)) == 5 );
}

namespace {

// The loopback address of family, AF_INET or AF_INET6, with port.
struct sockaddr_storage loopback(int family, uint16_t port)
{
    struct sockaddr_storage addr;
    memset(&addr, 0, sizeof(addr));
    if (family == AF_INET6) {
        struct sockaddr_in6* in6 = (struct sockaddr_in6*)&addr;
        in6->sin6_family = AF_INET6;
        in6->sin6_addr = in6addr_loopback;
        in6->sin6_port = htons(port);
    } else {
        struct sockaddr_in* in = (struct sockaddr_in*)&addr;
        in->sin_family = AF_INET;
        in->sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        in->sin_port = htons(port);
    }
    return addr;
}

socklen_t length_of(int family)
{
    return family == AF_INET6 ? sizeof(struct sockaddr_in6) : sizeof(struct sockaddr_in);
}

// A TLS server on a loopback port of its own, IPv4's or IPv6's, with the
// certificate for localhost, taking connections one after another until the
// test is done. listening is false where the family can't be listened on.
// With greet, it sends a byte once the handshake is done: in TLS 1.3, the
// client reads the server's session tickets on its way to it.
struct LocalServer {
    int family;
    bool greet;
    int listen_fd;
    bool listening;
    uint16_t port;
    SSL_CTX* ctx;
    bool stopping;
    std::thread thread;

    // With version, the only TLS version it takes, and with ciphers, the only
    // TLS 1.2 and earlier suites, older ones included.
    explicit LocalServer(int family = AF_INET, bool greet = false, int version = 0,
            const char* ciphers = nullptr) : family(family),
            greet(greet), listening(false), port(0), ctx(nullptr), stopping(false) {
        signal(SIGPIPE, SIG_IGN);
        listen_fd = socket(family, SOCK_STREAM, 0);
        if (listen_fd < 0) {
            return;
        }
        struct sockaddr_storage addr = loopback(family, 0);
        if (bind(listen_fd, (struct sockaddr*)&addr, length_of(family)) != 0) {
            return;
        }
        REQUIRE( listen(listen_fd, 4) == 0 );
        socklen_t len = sizeof(addr);
        REQUIRE( getsockname(listen_fd, (struct sockaddr*)&addr, &len) == 0 );
        port = ntohs(family == AF_INET6 ?
                ((struct sockaddr_in6*)&addr)->sin6_port : ((struct sockaddr_in*)&addr)->sin_port);
        listening = true;
        // So that it never waits for ever, whatever the test does.
        struct timeval timeout = { 10, 0 };
        setsockopt(listen_fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));

        SSL_library_init();
        ctx = SSL_CTX_new(SSLv23_server_method());
        REQUIRE( SSL_CTX_use_certificate(ctx, server_certificate()) == 1 );
        REQUIRE( SSL_CTX_use_PrivateKey(ctx, server_key()) == 1 );
#if (OPENSSL_VERSION_NUMBER < 0x10100000L)
        // ECDHE, which 1.0.2 has a server offer only when told to, and the
        // port asks for, as servers have it.
        REQUIRE( SSL_CTX_set_ecdh_auto(ctx, 1) == 1 );
#endif
        if (version != 0) {
#if (OPENSSL_VERSION_NUMBER < 0x10100000L)
            long off = SSL_OP_NO_SSLv3 | SSL_OP_NO_TLSv1 | SSL_OP_NO_TLSv1_1 | SSL_OP_NO_TLSv1_2;
            off &= ~(version == TLS1_VERSION ? SSL_OP_NO_TLSv1 :
                    version == TLS1_1_VERSION ? SSL_OP_NO_TLSv1_1 : SSL_OP_NO_TLSv1_2);
            SSL_CTX_set_options(ctx, off);
#else
            REQUIRE( SSL_CTX_set_min_proto_version(ctx, version) == 1 );
            REQUIRE( SSL_CTX_set_max_proto_version(ctx, version) == 1 );
#endif
        }
        if (ciphers != nullptr) {
#if (OPENSSL_VERSION_NUMBER < 0x10100000L)
            const std::string list = ciphers;
#else
            // Security level 0, where TLS 1.0, 1.1 and SHA-1 still are.
            const std::string list = std::string(ciphers) + ":@SECLEVEL=0";
#endif
            REQUIRE( SSL_CTX_set_cipher_list(ctx, list.c_str()) == 1 );
        }
        thread = std::thread([this] { serve(); });
    }

    ~LocalServer() {
        if (!listening) {
            if (listen_fd >= 0) {
                close(listen_fd);
            }
            return;
        }
        stopping = true;
        // Wakes accept() with a connection that only says to stop.
        int fd = socket(family, SOCK_STREAM, 0);
        struct sockaddr_storage addr = loopback(family, port);
        connect(fd, (struct sockaddr*)&addr, length_of(family));
        thread.join();
        close(fd);
        close(listen_fd);
        SSL_CTX_free(ctx);
    }

    void serve() {
        while (true) {
            int fd = accept(listen_fd, nullptr, nullptr);
            if (fd < 0 || stopping) {
                if (fd >= 0) {
                    close(fd);
                }
                return;
            }
            struct timeval timeout = { 10, 0 };
            setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
            SSL* ssl = SSL_new(ctx);
            SSL_set_fd(ssl, fd);
            if (SSL_accept(ssl) == 1) {
                if (greet) {
                    SSL_write(ssl, "!", 1);
                }
                // Until the client closes.
                char c;
                SSL_read(ssl, &c, 1);
            }
            SSL_free(ssl);
            close(fd);
            ERR_clear_error();
        }
    }
};

// A TLS 1.0 ServerHello, for TLS_RSA_WITH_AES_128_CBC_SHA: what a server of
// TLS 1.0 alone answers a client that doesn't say which versions it takes.
const unsigned char TLS10_SERVER_HELLO[] = {
    0x16, 0x03, 0x01, 0x00, 0x2a,  // a handshake record of TLS 1.0, 42 bytes
    0x02, 0x00, 0x00, 0x26,        // ServerHello, 38 bytes
    0x03, 0x01,                    // TLS 1.0
    0x5c, 0x1f, 0x4e, 0x0b, 0x7a, 0x31, 0x22, 0x90, 0x6d, 0x18, 0x45, 0xe2, 0x03, 0xaa, 0x67, 0x0c,
    0x91, 0x3b, 0x58, 0x2f, 0xd4, 0x10, 0x86, 0x7e, 0x29, 0xc5, 0x33, 0x0a, 0x64, 0xbe, 0x17, 0x4d,
    0x00,                          // no session ID
    0x00, 0x2f,                    // TLS_RSA_WITH_AES_128_CBC_SHA
    0x00,                          // no compression
};

// A fatal alert of TLS 1.2's, of the given description.
std::string fatal_alert(unsigned char description)
{
    const unsigned char alert[] = { 0x15, 0x03, 0x03, 0x00, 0x02, 0x02, description };
    return std::string((const char*)alert, sizeof(alert));
}

// A server on 127.0.0.1 that answers what it reads with response, by default
// an HTTP response: not TLS.
struct PlainServer {
    int listen_fd;
    uint16_t port;
    std::thread thread;

    explicit PlainServer(std::string response =
            "HTTP/1.1 400 Bad Request\r\nContent-Length: 0\r\n\r\n") :
            listen_fd(socket(AF_INET, SOCK_STREAM, 0)), port(0) {
        REQUIRE( listen_fd >= 0 );
        struct sockaddr_storage addr = loopback(AF_INET, 0);
        REQUIRE( bind(listen_fd, (struct sockaddr*)&addr, length_of(AF_INET)) == 0 );
        REQUIRE( listen(listen_fd, 1) == 0 );
        socklen_t len = sizeof(addr);
        REQUIRE( getsockname(listen_fd, (struct sockaddr*)&addr, &len) == 0 );
        port = ntohs(((struct sockaddr_in*)&addr)->sin_port);
        thread = std::thread([this, response] {
            int fd = accept(listen_fd, nullptr, nullptr);
            if (fd < 0) {
                return;
            }
            char buffer[2048];
            (void)recv(fd, buffer, sizeof(buffer), 0);
            (void)send(fd, response.data(), response.size(), 0);
            // For the client to close first.
            (void)recv(fd, buffer, sizeof(buffer), 0);
            close(fd);
        });
    }

    ~PlainServer() {
        shutdown(listen_fd, SHUT_RDWR);
        thread.join();
        close(listen_fd);
    }
};


// A file of CA certificates with the server's, removed at the end.
struct CaFile : test_x509::PemFile {
    explicit CaFile(X509* cert = server_certificate()) : PemFile(test_x509::pem_of(cert)) {}
};

// A directory of CA certificates named by hash, with the server's.
struct CaPath {
    char dir[64];
    std::string file;

    CaPath() {
        strcpy(dir, "/tmp/ebisu_ca_dir_XXXXXX");
        REQUIRE( mkdtemp(dir) != nullptr );
        char name[32];
        snprintf(name, sizeof(name), "%08lx.0", X509_subject_name_hash(server_certificate()));
        file = std::string(dir) + "/" + name;
        FILE* f = fopen(file.c_str(), "w");
        REQUIRE( f != nullptr );
        REQUIRE( PEM_write_X509(f, server_certificate()) == 1 );
        fclose(f);
    }

    ~CaPath() {
        unlink(file.c_str());
        rmdir(dir);
    }
};

ebisu_sock_code_t connect_to(ebisu_openssl_socket_t* sock, const LocalServer& server)
{
    return sock->base.ops->connect(&sock->base, "localhost", server.port);
}

}

TEST_CASE( "The OpenSSL socket trusts the CA certificates of its configuration" ) {
    LocalServer server;
    REQUIRE( server.listening );

    SECTION("from a file") {
        CaFile ca;
        ebisu_openssl_tls_t tls;
        REQUIRE( ebisu_openssl_tls_init(&tls, ca.path, nullptr, nullptr) );
        ebisu_openssl_socket_t sock;
        ebisu_openssl_socket_init(&sock, 5, 5);
        ebisu_openssl_socket_set_tls(&sock, &tls);
        REQUIRE( connect_to(&sock, server) == EBISU_SOCK_OK );
        CHECK( sock.base.ops->close(&sock.base) == EBISU_SOCK_OK );
        ebisu_openssl_tls_free(&tls);
    }

    SECTION("from a directory") {
        CaPath ca;
        ebisu_openssl_tls_t tls;
        REQUIRE( ebisu_openssl_tls_init(&tls, nullptr, ca.dir, nullptr) );
        ebisu_openssl_socket_t sock;
        ebisu_openssl_socket_init(&sock, 5, 5);
        ebisu_openssl_socket_set_tls(&sock, &tls);
        REQUIRE( connect_to(&sock, server) == EBISU_SOCK_OK );
        CHECK( sock.base.ops->close(&sock.base) == EBISU_SOCK_OK );
        ebisu_openssl_tls_free(&tls);
    }

    SECTION("and the system's, which don't know the server, without one") {
        ebisu_openssl_socket_t sock;
        ebisu_openssl_socket_init(&sock, 5, 5);
        CHECK( connect_to(&sock, server) == EBISU_SOCK_FAIL );
    }
}

namespace {

// Has server speak TLS 1.2 at most, where its suites count, with these only.
void limit_server(LocalServer& server, const char* ciphers)
{
#if (OPENSSL_VERSION_NUMBER >= 0x10100000L)
    REQUIRE( SSL_CTX_set_max_proto_version(server.ctx, TLS1_2_VERSION) == 1 );
#endif
    REQUIRE( SSL_CTX_set_cipher_list(server.ctx, ciphers) == 1 );
}

}

// The port took the suites OpenSSL's build defaults to, and from OpenSSL 1.1
// on, protocol versions from TLS 1.0.
TEST_CASE( "The OpenSSL socket asks for TLS 1.2 or later, with forward secrecy and authenticated encryption" ) {
    LocalServer server;
    REQUIRE( server.listening );
    CaFile ca;
    ebisu_openssl_tls_t tls;
    REQUIRE( ebisu_openssl_tls_init(&tls, ca.path, nullptr, nullptr) );
    ebisu_openssl_socket_t sock;
    ebisu_openssl_socket_init(&sock, 5, 5);
    ebisu_openssl_socket_set_tls(&sock, &tls);

    SECTION("a server with such a suite is connected to with it") {
        limit_server(server, "ECDHE-RSA-AES128-GCM-SHA256");
        REQUIRE( connect_to(&sock, server) == EBISU_SOCK_OK );
        CHECK( std::string(SSL_get_cipher_name(sock.ssl)) == "ECDHE-RSA-AES128-GCM-SHA256" );
        CHECK( sock.base.ops->close(&sock.base) == EBISU_SOCK_OK );
    }

    SECTION("a server with only RSA key exchange is refused") {
        limit_server(server, "AES128-GCM-SHA256:AES128-SHA");
        CHECK( connect_to(&sock, server) == EBISU_SOCK_FAIL );
    }

    SECTION("a server with only CBC suites is refused") {
        limit_server(server, "ECDHE-RSA-AES128-SHA:ECDHE-RSA-AES128-SHA256");
        CHECK( connect_to(&sock, server) == EBISU_SOCK_FAIL );
    }

    SECTION("a server with TLS 1.1 at most is refused") {
        SSL_CTX_set_options(server.ctx, SSL_OP_NO_TLSv1_2);
#ifdef SSL_OP_NO_TLSv1_3
        SSL_CTX_set_options(server.ctx, SSL_OP_NO_TLSv1_3);
#endif
#if (OPENSSL_VERSION_NUMBER >= 0x10100000L)
        // Which OpenSSL 3 allows only at security level 0.
        SSL_CTX_set_security_level(server.ctx, 0);
#endif
        CHECK( connect_to(&sock, server) == EBISU_SOCK_FAIL );
    }

    ebisu_openssl_tls_free(&tls);
}

TEST_CASE( "A TLS configuration whose CA certificates can't be loaded fails" ) {
    ebisu_openssl_tls_t tls;
    CHECK_FALSE( ebisu_openssl_tls_init(&tls, "/nonexistent/ca.pem", nullptr, nullptr) );
    CHECK( tls.ssl_ctx == nullptr );

    // And says why, to who asks: OpenSSL's first error of the call, whatever
    // an earlier one left in the queue.
#if (OPENSSL_VERSION_NUMBER >= 0x30000000L)
    ERR_raise(ERR_LIB_USER, 1);
#else
    ERR_put_error(ERR_LIB_USER, 0, 1, __FILE__, __LINE__);
#endif
    unsigned long error = 0;
    CHECK_FALSE( ebisu_openssl_tls_init(&tls, "/nonexistent/ca.pem", nullptr, &error) );
    CHECK( error != 0 );
    CHECK( ERR_GET_LIB(error) != ERR_LIB_USER );
    // With the rest of it still in the queue.
    CHECK( ERR_peek_error() == error );
    ERR_clear_error();

    // 0 when it doesn't fail.
    CaFile ca;
    error = 1;
    REQUIRE( ebisu_openssl_tls_init(&tls, ca.path, nullptr, &error) );
    CHECK( error == 0 );
    ebisu_openssl_tls_free(&tls);
}

// The CA certificates were parsed again for every connection, each with an
// SSL_CTX of its own.
TEST_CASE( "The OpenSSL sockets of a configuration share its SSL_CTX" ) {
    LocalServer server;
    REQUIRE( server.listening );
    CaFile ca;
    ebisu_openssl_tls_t tls;
    REQUIRE( ebisu_openssl_tls_init(&tls, ca.path, nullptr, nullptr) );

    ebisu_openssl_socket_t first;
    ebisu_openssl_socket_init(&first, 5, 5);
    ebisu_openssl_socket_set_tls(&first, &tls);
    ebisu_openssl_socket_t second;
    ebisu_openssl_socket_init(&second, 5, 5);
    ebisu_openssl_socket_set_tls(&second, &tls);

    for (ebisu_openssl_socket_t* sock : { &first, &second, &first }) {
        REQUIRE( connect_to(sock, server) == EBISU_SOCK_OK );
        CHECK( SSL_get_SSL_CTX(sock->ssl) == tls.ssl_ctx );
        CHECK( sock->base.ops->close(&sock->base) == EBISU_SOCK_OK );
    }
    ebisu_openssl_tls_free(&tls);
}

namespace {

// Connects sock to server, reads its greeting, and closes, saying whether the
// connection resumed a session.
bool connect_resumed(ebisu_openssl_socket_t* sock, const LocalServer& server)
{
    REQUIRE( connect_to(sock, server) == EBISU_SOCK_OK );
    bool resumed = SSL_session_reused(sock->ssl) == 1;
    char c = 0;
    size_t received = 0;
    CHECK( sock->base.ops->recv(&sock->base, &c, 1, &received) == EBISU_SOCK_OK );
    CHECK( received == 1 );
    CHECK( sock->base.ops->close(&sock->base) == EBISU_SOCK_OK );
    return resumed;
}

}

// Every connection made a full handshake, though each request has one of its
// own: the configuration now keeps the session of the last connection to a
// host, for the next to resume.
TEST_CASE( "The OpenSSL socket resumes the session of the last connection to the host" ) {
    LocalServer server(AF_INET, true);
    REQUIRE( server.listening );
    CaFile ca;
    ebisu_openssl_tls_t tls;
    REQUIRE( ebisu_openssl_tls_init(&tls, ca.path, nullptr, nullptr) );
    ebisu_openssl_socket_t sock;
    ebisu_openssl_socket_init(&sock, 5, 5);
    ebisu_openssl_socket_set_tls(&sock, &tls);

    CHECK_FALSE( connect_resumed(&sock, server) );

    SECTION("the next connection resumes it, and the one after") {
        CHECK( connect_resumed(&sock, server) );
        CHECK( connect_resumed(&sock, server) );
    }

    SECTION("another socket of the configuration resumes it") {
        ebisu_openssl_socket_t other;
        ebisu_openssl_socket_init(&other, 5, 5);
        ebisu_openssl_socket_set_tls(&other, &tls);
        CHECK( connect_resumed(&other, server) );
    }

    SECTION("a socket of another configuration doesn't") {
        ebisu_openssl_tls_t other_tls;
        REQUIRE( ebisu_openssl_tls_init(&other_tls, ca.path, nullptr, nullptr) );
        ebisu_openssl_socket_t other;
        ebisu_openssl_socket_init(&other, 5, 5);
        ebisu_openssl_socket_set_tls(&other, &other_tls);
        CHECK_FALSE( connect_resumed(&other, server) );
        ebisu_openssl_tls_free(&other_tls);
    }

    SECTION("a connection to another port doesn't, and each keeps its own") {
        LocalServer other(AF_INET, true);
        REQUIRE( other.listening );
        CHECK_FALSE( connect_resumed(&sock, other) );
        CHECK( connect_resumed(&sock, server) );
        CHECK( connect_resumed(&sock, other) );
    }

    SECTION("more hosts than it keeps push the oldest out") {
        std::vector<std::unique_ptr<LocalServer>> others;
        for (int i = 0; i < 4; ++i) {
            others.emplace_back(new LocalServer(AF_INET, true));
            REQUIRE( others.back()->listening );
            CHECK_FALSE( connect_resumed(&sock, *others.back()) );
        }
        CHECK_FALSE( connect_resumed(&sock, server) );
        CHECK( connect_resumed(&sock, *others.back()) );
    }

    // What the configuration kept is freed with it, which valgrind checks.
    ebisu_openssl_tls_free(&tls);
}

// A resumed connection checks no certificate, so a session was resumed for as
// long as the server took it, which can be many hours. It is now offered for
// an hour after the full handshake that checked the server's certificate, or
// as long as ebisu_openssl_tls_set_session_lifetime() sets, however often it
// is resumed meanwhile and whatever new tickets the server gives.
TEST_CASE( "The OpenSSL socket resumes a session for as long as it is set to" ) {
    // TLS 1.3, which gives new tickets on each connection, resumed or not,
    // and TLS 1.2, which gives one with each full handshake.
    const int version = GENERATE(0, TLS1_2_VERSION);
    INFO( "version " << version );
    {
        LocalServer server(AF_INET, true, version);
        REQUIRE( server.listening );
        CaFile ca;
        ebisu_openssl_tls_t tls;
        REQUIRE( ebisu_openssl_tls_init(&tls, ca.path, nullptr, nullptr) );
        ebisu_openssl_socket_t sock;
        ebisu_openssl_socket_init(&sock, 5, 5);
        ebisu_openssl_socket_set_tls(&sock, &tls);

        SECTION("for the time set after the full handshake, resumed or not meanwhile") {
            // Resumed after 2.5 seconds, and then not after 4.5, though only
            // 2 after the connection that resumed, and the tickets TLS 1.3
            // gave it.
            REQUIRE( ebisu_openssl_tls_set_session_lifetime(&tls, 4) );
            CHECK_FALSE( connect_resumed(&sock, server) );
            std::this_thread::sleep_for(std::chrono::milliseconds(2500));
            CHECK( connect_resumed(&sock, server) );
            std::this_thread::sleep_for(std::chrono::milliseconds(2000));
            CHECK_FALSE( connect_resumed(&sock, server) );
            // The session of that full handshake.
            CHECK( connect_resumed(&sock, server) );
        }

        SECTION("for none with 0") {
            REQUIRE( ebisu_openssl_tls_set_session_lifetime(&tls, 0) );
            CHECK_FALSE( connect_resumed(&sock, server) );
            CHECK_FALSE( connect_resumed(&sock, server) );
        }

        SECTION("for an hour unless set") {
            CHECK_FALSE( connect_resumed(&sock, server) );
            CHECK( connect_resumed(&sock, server) );
        }

        ebisu_openssl_tls_free(&tls);
    }

    SECTION("not for a configuration that wasn't set up") {
        ebisu_openssl_tls_t tls;
        memset(&tls, 0, sizeof(tls));
        CHECK_FALSE( ebisu_openssl_tls_set_session_lifetime(&tls, 60) );
    }
}

namespace {

// Whether host has addresses of both IPv4 and IPv6.
bool has_both_families(const char* host)
{
    struct addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    struct addrinfo* addrs = nullptr;
    if (getaddrinfo(host, "443", &hints, &addrs) != 0) {
        return false;
    }
    bool v4 = false;
    bool v6 = false;
    for (struct addrinfo* ai = addrs; ai != nullptr; ai = ai->ai_next) {
        v4 = v4 || ai->ai_family == AF_INET;
        v6 = v6 || ai->ai_family == AF_INET6;
    }
    freeaddrinfo(addrs);
    return v4 && v6;
}

}

// The port looked hosts up with gethostbyname(), which knows IPv4 only, and
// connected to the first address it gave: a server on another was out of
// reach.
TEST_CASE( "The OpenSSL socket tries each of the host's addresses" ) {
    if (!has_both_families("localhost")) {
        SKIP( "localhost has no IPv4 and IPv6 addresses both" );
    }
    for (int family : { AF_INET, AF_INET6 }) {
        INFO( "server on " << (family == AF_INET6 ? "IPv6" : "IPv4") );
        LocalServer server(family);
        if (!server.listening) {
            WARN( "can't listen on loopback of this family: skipped" );
            continue;
        }
        CaFile ca;
        ebisu_openssl_tls_t tls;
        REQUIRE( ebisu_openssl_tls_init(&tls, ca.path, nullptr, nullptr) );
        for (unsigned int timeout : { 5u, 0u }) {
            INFO( "connect timeout " << timeout );
            ebisu_openssl_socket_t sock;
            ebisu_openssl_socket_init(&sock, 5, 5);
            ebisu_openssl_socket_set_connect_timeout(&sock, timeout);
            ebisu_openssl_socket_set_tls(&sock, &tls);
            REQUIRE( connect_to(&sock, server) == EBISU_SOCK_OK );
            CHECK( sock.base.ops->close(&sock.base) == EBISU_SOCK_OK );
        }
        ebisu_openssl_tls_free(&tls);
    }
}

namespace {

ebisu_sock_error_t last_error(ebisu_openssl_socket_t* sock, long* detail)
{
    REQUIRE( sock->base.ops->last_error != nullptr );
    return sock->base.ops->last_error(&sock->base, detail);
}

}

// Every failure to connect was the same EBISU_SOCK_FAIL, a host that didn't
// resolve and a certificate refused alike. last_error tells them apart.
TEST_CASE( "The OpenSSL socket says why it failed" ) {
    ebisu_openssl_socket_t sock;
    ebisu_openssl_socket_init(&sock, 5, 5);
    long detail = -1;

    SECTION("a host that doesn't resolve, with the resolver's error") {
        for (unsigned int timeout : { 5u, 0u }) {
            INFO( "connect timeout " << timeout );
            ebisu_openssl_socket_set_connect_timeout(&sock, timeout);
            REQUIRE( sock.base.ops->connect(&sock.base, "ebisu-test.invalid", 443) == EBISU_SOCK_FAIL );
            CHECK( last_error(&sock, &detail) == EBISU_SOCK_ERROR_DNS );
            CHECK( detail != 0 );
        }
    }

    SECTION("an address that doesn't answer in time") {
        test_sockets::unanswered_port unanswered;
        REQUIRE( unanswered.ready() );
        ebisu_openssl_socket_set_connect_timeout(&sock, 1);
        REQUIRE( sock.base.ops->connect(&sock.base, "127.0.0.1", unanswered.port) ==
                EBISU_SOCK_FAIL );
        const ebisu_sock_error_t why = last_error(&sock, &detail);
        INFO( "detail " << detail << " (" << strerror((int)detail) << ")" );
        CHECK( why == EBISU_SOCK_ERROR_TIMEOUT );
        CHECK( detail == 0 );
    }

    SECTION("a certificate refused, with why") {
        LocalServer server;
        REQUIRE( server.listening );
        // The system's CA certificates, which don't know the server's.
        REQUIRE( connect_to(&sock, server) == EBISU_SOCK_FAIL );
        CHECK( last_error(&sock, &detail) == EBISU_SOCK_ERROR_VERIFY );
        CHECK( detail == X509_V_ERR_DEPTH_ZERO_SELF_SIGNED_CERT );
    }

    SECTION("a handshake that fails for no suite in common, with OpenSSL's error") {
        LocalServer server;
        REQUIRE( server.listening );
#if (OPENSSL_VERSION_NUMBER >= 0x10100000L)
        REQUIRE( SSL_CTX_set_max_proto_version(server.ctx, TLS1_2_VERSION) == 1 );
#endif
        // Suites the port doesn't offer.
        REQUIRE( SSL_CTX_set_cipher_list(server.ctx, "AES128-SHA") == 1 );
        CaFile ca;
        ebisu_openssl_tls_t tls;
        REQUIRE( ebisu_openssl_tls_init(&tls, ca.path, nullptr, nullptr) );
        ebisu_openssl_socket_set_tls(&sock, &tls);
        REQUIRE( connect_to(&sock, server) == EBISU_SOCK_FAIL );
        CHECK( last_error(&sock, &detail) == EBISU_SOCK_ERROR_TLS_MISMATCH );
        CHECK( detail != 0 );
        ebisu_openssl_tls_free(&tls);
    }

    SECTION("a handshake that fails otherwise, with OpenSSL's error") {
        PlainServer plain;
        REQUIRE( sock.base.ops->connect(&sock.base, "127.0.0.1", plain.port) == EBISU_SOCK_FAIL );
        CHECK( last_error(&sock, &detail) == EBISU_SOCK_ERROR_TLS );
        CHECK( detail != 0 );
    }
}

namespace {

// A server that takes one connection and does with it what it is given to,
// until the client closes or the test ends.
struct RawServer {
    int listen_fd;
    uint16_t port;
    std::atomic<bool> stopping;
    std::thread thread;

    explicit RawServer(std::function<void(int fd, const std::atomic<bool>& stopping)> serve) :
            listen_fd(socket(AF_INET, SOCK_STREAM, 0)), port(0), stopping(false) {
        REQUIRE( listen_fd >= 0 );
        struct sockaddr_storage addr = loopback(AF_INET, 0);
        REQUIRE( bind(listen_fd, (struct sockaddr*)&addr, length_of(AF_INET)) == 0 );
        REQUIRE( listen(listen_fd, 1) == 0 );
        socklen_t len = sizeof(addr);
        REQUIRE( getsockname(listen_fd, (struct sockaddr*)&addr, &len) == 0 );
        port = ntohs(((struct sockaddr_in*)&addr)->sin_port);
        thread = std::thread([this, serve] {
            int fd = accept(listen_fd, nullptr, nullptr);
            if (fd < 0) {
                return;
            }
            serve(fd, stopping);
            close(fd);
        });
    }

    ~RawServer() {
        stopping = true;
        shutdown(listen_fd, SHUT_RDWR);
        thread.join();
        close(listen_fd);
    }
};

// Says nothing, for as long as the client stays.
void say_nothing(int fd, const std::atomic<bool>&)
{
    char buffer[2048];
    while (recv(fd, buffer, sizeof(buffer), 0) > 0) {
    }
}

// The start of a handshake record of 16384 bytes, then a byte of it every
// 100 ms: each wait for the server is short, and there is no end to them.
void drip(int fd, const std::atomic<bool>& stopping)
{
    const char header[] = { 0x16, 0x03, 0x03, 0x40, 0x00 };
    (void)send(fd, header, sizeof(header), MSG_NOSIGNAL);
    for (int i = 0; i < 300 && !stopping; ++i) {
        const char byte = 0x02;
        if (send(fd, &byte, 1, MSG_NOSIGNAL) != 1) {
            return;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
}

double seconds_since(std::chrono::steady_clock::time_point start)
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

}

// The receive and send timeouts bound each wait for the server, and not how
// many of them a handshake takes.
TEST_CASE( "The OpenSSL socket gives up a handshake at its connect timeout" ) {
    ebisu_openssl_socket_t sock;
    long detail = -1;

    SECTION("with a server that says nothing, and no receive timeout") {
        RawServer server(say_nothing);
        ebisu_openssl_socket_init(&sock, 0, 0);
        ebisu_openssl_socket_set_connect_timeout(&sock, 1);
        auto start = std::chrono::steady_clock::now();
        CHECK( sock.base.ops->connect(&sock.base, "127.0.0.1", server.port) == EBISU_SOCK_FAIL );
        CHECK( seconds_since(start) >= 0.9 );
        CHECK( seconds_since(start) < 4 );
        CHECK( last_error(&sock, &detail) == EBISU_SOCK_ERROR_TIMEOUT );
    }

    SECTION("with a server that sends a byte at a time, each within the receive timeout") {
        RawServer server(drip);
        ebisu_openssl_socket_init(&sock, 5, 5);
        ebisu_openssl_socket_set_connect_timeout(&sock, 1);
        auto start = std::chrono::steady_clock::now();
        CHECK( sock.base.ops->connect(&sock.base, "127.0.0.1", server.port) == EBISU_SOCK_FAIL );
        CHECK( seconds_since(start) >= 0.9 );
        CHECK( seconds_since(start) < 4 );
        CHECK( last_error(&sock, &detail) == EBISU_SOCK_ERROR_TIMEOUT );
    }

    SECTION("at the receive timeout, if that comes first") {
        RawServer server(say_nothing);
        ebisu_openssl_socket_init(&sock, 1, 1);
        ebisu_openssl_socket_set_connect_timeout(&sock, 30);
        auto start = std::chrono::steady_clock::now();
        CHECK( sock.base.ops->connect(&sock.base, "127.0.0.1", server.port) == EBISU_SOCK_FAIL );
        CHECK( seconds_since(start) >= 0.9 );
        CHECK( seconds_since(start) < 4 );
        CHECK( last_error(&sock, &detail) == EBISU_SOCK_ERROR_TIMEOUT );
    }

    SECTION("without a connect timeout, at the receive timeout alone, as before") {
        RawServer server(say_nothing);
        ebisu_openssl_socket_init(&sock, 1, 1);
        ebisu_openssl_socket_set_connect_timeout(&sock, 0);
        auto start = std::chrono::steady_clock::now();
        CHECK( sock.base.ops->connect(&sock.base, "127.0.0.1", server.port) == EBISU_SOCK_FAIL );
        CHECK( seconds_since(start) >= 0.9 );
        CHECK( seconds_since(start) < 4 );
        CHECK( last_error(&sock, &detail) == EBISU_SOCK_ERROR_TIMEOUT );
    }

    SECTION("and a handshake within it leaves a socket that blocks, with its receive timeout") {
        LocalServer server;
        REQUIRE( server.listening );
        CaFile ca;
        ebisu_openssl_tls_t tls;
        REQUIRE( ebisu_openssl_tls_init(&tls, ca.path, nullptr, nullptr) );
        ebisu_openssl_socket_init(&sock, 1, 5);
        ebisu_openssl_socket_set_connect_timeout(&sock, 5);
        ebisu_openssl_socket_set_tls(&sock, &tls);
        REQUIRE( connect_to(&sock, server) == EBISU_SOCK_OK );
        CHECK( (fcntl(sock.socket, F_GETFL, 0) & O_NONBLOCK) == 0 );
        char buffer[16];
        size_t received = 0;
        auto start = std::chrono::steady_clock::now();
        CHECK( sock.base.ops->recv(&sock.base, buffer, sizeof(buffer), &received) == EBISU_SOCK_FAIL );
        CHECK( last_error(&sock, &detail) == EBISU_SOCK_ERROR_TIMEOUT );
        CHECK( seconds_since(start) >= 0.9 );
        CHECK( sock.base.ops->close(&sock.base) == EBISU_SOCK_OK );
        ebisu_openssl_tls_free(&tls);
    }
}

TEST_CASE( "The OpenSSL socket says a receive timed out, or a peer went" ) {
    Connection c;
    long detail = -1;

    SECTION("a receive that times out") {
        char buffer[16];
        size_t received = 0;
        REQUIRE( c.client.base.ops->recv(&c.client.base, buffer, sizeof(buffer), &received) == EBISU_SOCK_FAIL );
        CHECK( last_error(&c.client, &detail) == EBISU_SOCK_ERROR_TIMEOUT );
        CHECK( detail == 0 );
    }

    SECTION("a send to a peer that has gone") {
        c.close_server_socket();
        const char data[] = "hello";
        size_t sent = 0;
        ebisu_sock_code_t res = EBISU_SOCK_OK;
        for (int i = 0; i < 2 && res == EBISU_SOCK_OK; ++i) {
            res = c.client.base.ops->send(&c.client.base, data, sizeof(data), &sent);
        }
        REQUIRE( res == EBISU_SOCK_FAIL );
        CHECK( last_error(&c.client, &detail) == EBISU_SOCK_ERROR_CLOSED );
        CHECK( detail == EPIPE );
    }
}

namespace {

// What f wrote to stream, whose descriptor is fd.
std::string written_to(FILE* stream, int fd, const std::function<void()>& f)
{
    fflush(stream);
    FILE* captured = tmpfile();
    REQUIRE( captured != nullptr );
    int saved = dup(fd);
    dup2(fileno(captured), fd);
    f();
    fflush(stream);
    dup2(saved, fd);
    close(saved);
    std::string out;
    rewind(captured);
    char buff[256];
    size_t n;
    while ((n = fread(buff, 1, sizeof(buff), captured)) > 0) {
        out.append(buff, n);
    }
    fclose(captured);
    return out;
}

// What f wrote to stderr.
std::string stderr_of(const std::function<void()>& f)
{
    return written_to(stderr, 2, f);
}

#ifndef EBISU_NO_LOG
// What f wrote to stdout. Catch writes there too, so f mustn't check.
std::string stdout_of(const std::function<void()>& f)
{
    return written_to(stdout, 1, f);
}

bool starts_with(const std::string& s, const std::string& prefix)
{
    return s.compare(0, prefix.size(), prefix) == 0;
}
#endif

bool has(const std::string& s, const std::string& part)
{
    return s.find(part) != std::string::npos;
}

}

#ifndef EBISU_NO_LOG
// The port printed why it failed with printf(), to stdout, where an
// application running as a daemon had no say in where it went. Now it logs
// only to a logger, as the rest of ebisu does.
TEST_CASE( "The OpenSSL socket says why it failed to its logger, and nowhere without one" ) {
    SECTION("a host that doesn't resolve") {
        for (unsigned int timeout : { 5u, 0u }) {
            INFO( "connect timeout " << timeout );
            test_callbacks::LoggerCtx log;
            ebisu_openssl_socket_t sock;
            ebisu_openssl_socket_init(&sock, 0, 0);
            ebisu_openssl_socket_set_connect_timeout(&sock, timeout);
            ebisu_openssl_socket_set_logger(&sock, log.get());
            std::string err = stderr_of([&sock] {
                CHECK( sock.base.ops->connect(&sock.base, "ebisu-test.invalid", 443) == EBISU_SOCK_FAIL );
            });
            // Not empty, perhaps: under qemu-user, the emulator writes its own
            // warnings to the same stderr.
            CHECK_FALSE( has(err, "failed to") );
            REQUIRE( log.lines.size() == 1 );
            CHECK( log.lines[0].first == EBISU_LOG_ERROR );
            // With the resolver's reason, or, where its answer took longer
            // than the connect timeout, as on a runner whose name server is
            // slow to say there is no such name, without one.
            const std::string& message = log.lines[0].second;
            CHECK( (starts_with(message, "failed to look up ebisu-test.invalid: ") ||
                    (timeout > 0 && message == "failed to look up ebisu-test.invalid in time.")) );
            CHECK( log.lines[0].second.find('\n') == std::string::npos );
        }
    }

    SECTION("a certificate the socket doesn't trust") {
        LocalServer server;
        REQUIRE( server.listening );
        test_callbacks::LoggerCtx log;
        ebisu_openssl_socket_t sock;
        ebisu_openssl_socket_init(&sock, 5, 5);
        ebisu_openssl_socket_set_logger(&sock, log.get());
        std::string err = stderr_of([&sock, &server] {
            CHECK( connect_to(&sock, server) == EBISU_SOCK_FAIL );
        });
        CHECK_FALSE( has(err, "server certificate") );
        CHECK_FALSE( has(err, "failed to") );
        REQUIRE( log.lines.size() == 1 );
        CHECK( log.lines[0].first == EBISU_LOG_ERROR );
        CHECK( starts_with(log.lines[0].second, "server certificate for localhost rejected: ") );
    }

    SECTION("without a logger, nowhere") {
        LocalServer server;
        REQUIRE( server.listening );
        ebisu_openssl_socket_t unresolved;
        ebisu_openssl_socket_init(&unresolved, 0, 0);
        ebisu_openssl_socket_t untrusted;
        ebisu_openssl_socket_init(&untrusted, 5, 5);
        ebisu_sock_code_t resolve = EBISU_SOCK_OK;
        ebisu_sock_code_t trust = EBISU_SOCK_OK;
        std::string out;
        std::string err = stderr_of([&] {
            out = stdout_of([&] {
                resolve = unresolved.base.ops->connect(&unresolved.base, "ebisu-test.invalid", 443);
                trust = connect_to(&untrusted, server);
            });
        });
        CHECK( resolve == EBISU_SOCK_FAIL );
        CHECK( trust == EBISU_SOCK_FAIL );
        // Not empty, perhaps, as above.
        CHECK_FALSE( has(err, "failed to") );
        CHECK_FALSE( has(err, "server certificate") );
        CHECK_FALSE( has(out, "failed to") );
        CHECK_FALSE( has(out, "server certificate") );
        // Why, last_error still says.
        long detail = 0;
        CHECK( unresolved.base.ops->last_error(&unresolved.base, &detail) == EBISU_SOCK_ERROR_DNS );
        CHECK( untrusted.base.ops->last_error(&untrusted.base, &detail) == EBISU_SOCK_ERROR_VERIFY );
    }
}
#else
// Built without logging, it says why it failed through last_error alone.
TEST_CASE( "The OpenSSL socket built without logging logs nothing, to its logger or to stderr" ) {
    long detail = 0;

    SECTION("a host that doesn't resolve") {
        test_callbacks::LoggerCtx log;
        ebisu_openssl_socket_t sock;
        ebisu_openssl_socket_init(&sock, 0, 0);
        ebisu_openssl_socket_set_logger(&sock, log.get());
        std::string err = stderr_of([&sock] {
            CHECK( sock.base.ops->connect(&sock.base, "ebisu-test.invalid", 443) == EBISU_SOCK_FAIL );
        });
        CHECK_FALSE( has(err, "failed to") );
        CHECK( log.lines.empty() );
        CHECK( sock.base.ops->last_error(&sock.base, &detail) == EBISU_SOCK_ERROR_DNS );
    }

    SECTION("a certificate the socket doesn't trust") {
        LocalServer server;
        REQUIRE( server.listening );
        test_callbacks::LoggerCtx log;
        ebisu_openssl_socket_t sock;
        ebisu_openssl_socket_init(&sock, 5, 5);
        ebisu_openssl_socket_set_logger(&sock, log.get());
        std::string err = stderr_of([&sock, &server] {
            CHECK( connect_to(&sock, server) == EBISU_SOCK_FAIL );
        });
        CHECK_FALSE( has(err, "server certificate") );
        CHECK( log.lines.empty() );
        CHECK( sock.base.ops->last_error(&sock.base, &detail) == EBISU_SOCK_ERROR_VERIFY );
    }

    SECTION("without a logger") {
        ebisu_openssl_socket_t sock;
        ebisu_openssl_socket_init(&sock, 0, 0);
        std::string err = stderr_of([&sock] {
            CHECK( sock.base.ops->connect(&sock.base, "ebisu-test.invalid", 443) == EBISU_SOCK_FAIL );
        });
        CHECK_FALSE( has(err, "failed to") );
    }
}
#endif

namespace {

// The lookups the C library's getaddrinfo() is let do for hosts in this
// domain, which a test holds back while it keeps the gate closed, as a lookup
// waits on name servers that don't answer.
const char GATED_DOMAIN[] = ".lookup-gate.invalid";

pthread_mutex_t gate_mutex = PTHREAD_MUTEX_INITIALIZER;
pthread_cond_t gate_cond = PTHREAD_COND_INITIALIZER;
bool gate_closed = false;
// Lookups of the domain started, and those held back still.
int gated_lookups = 0;
int gated_waiting = 0;

bool is_gated(const char* host)
{
    size_t length = strlen(host);
    size_t domain = sizeof(GATED_DOMAIN) - 1;
    return length > domain && strcmp(host + length - domain, GATED_DOMAIN) == 0;
}

typedef int (*getaddrinfo_t)(const char*, const char*, const struct addrinfo*,
        struct addrinfo**);

getaddrinfo_t libc_getaddrinfo()
{
    static getaddrinfo_t libc = (getaddrinfo_t)dlsym(RTLD_NEXT, "getaddrinfo");
    return libc;
}

// Closes the gate while it lives, and opens it again once the lookups it held
// back have gone through.
struct ClosedGate {
    ClosedGate() { close(); }

    ~ClosedGate() { open(); }

    void close()
    {
        pthread_mutex_lock(&gate_mutex);
        gate_closed = true;
        pthread_mutex_unlock(&gate_mutex);
    }

    void open()
    {
        pthread_mutex_lock(&gate_mutex);
        gate_closed = false;
        pthread_cond_broadcast(&gate_cond);
        while (gated_waiting > 0) {
            pthread_cond_wait(&gate_cond, &gate_mutex);
        }
        pthread_mutex_unlock(&gate_mutex);
    }

    int lookups()
    {
        pthread_mutex_lock(&gate_mutex);
        int count = gated_lookups;
        pthread_mutex_unlock(&gate_mutex);
        return count;
    }
};

ebisu_sock_code_t connect_within(ebisu_openssl_socket_t* sock, unsigned int timeout,
        const char* host, uint16_t port)
{
    ebisu_openssl_socket_init(sock, 0, 0);
    ebisu_openssl_socket_set_connect_timeout(sock, timeout);
    return sock->base.ops->connect(&sock->base, host, port);
}

}

// The one the port calls, rather than the C library's, which it hands what the
// gate doesn't hold back, and the lookups it held back once it opens, for the
// loopback.
extern "C" int getaddrinfo(const char* host, const char* service,
        const struct addrinfo* hints, struct addrinfo** out)
{
    if (host == nullptr || !is_gated(host)) {
        return libc_getaddrinfo()(host, service, hints, out);
    }
    pthread_mutex_lock(&gate_mutex);
    ++gated_lookups;
    ++gated_waiting;
    while (gate_closed) {
        pthread_cond_wait(&gate_cond, &gate_mutex);
    }
    int ret = libc_getaddrinfo()("127.0.0.1", service, hints, out);
    --gated_waiting;
    pthread_cond_broadcast(&gate_cond);
    pthread_mutex_unlock(&gate_mutex);
    return ret;
}

// A connect that gave up on a lookup left it running on its thread, as
// getaddrinfo() can't be stopped, and the next connect started another: where
// the name servers didn't answer, each connect left a thread waiting.
TEST_CASE( "The OpenSSL socket doesn't look a host up again while a lookup of it runs" ) {
    const test_sockets::refusing_port refusing;
    REQUIRE( refusing.s != test_sockets::no_socket );
    const uint16_t port = refusing.port;
    ClosedGate gate;
    const int before = gate.lookups();
    ebisu_openssl_socket_t sock;
    long detail = 0;
    for (int i = 0; i < 3; ++i) {
        INFO( "connect " << i );
        CHECK( connect_within(&sock, 1, "a.lookup-gate.invalid", port) == EBISU_SOCK_FAIL );
        CHECK( last_error(&sock, &detail) == EBISU_SOCK_ERROR_TIMEOUT );
    }
    CHECK( gate.lookups() - before == 1 );

    // Another host, or another port, is looked up by itself.
    CHECK( connect_within(&sock, 1, "b.lookup-gate.invalid", port) == EBISU_SOCK_FAIL );
    CHECK( connect_within(&sock, 1, "a.lookup-gate.invalid", (uint16_t)(port ^ 1)) ==
            EBISU_SOCK_FAIL );
    CHECK( gate.lookups() - before == 3 );

    // Let through, the lookup gives the loopback, where nothing listens.
    gate.open();
    CHECK( connect_within(&sock, 5, "a.lookup-gate.invalid", port) == EBISU_SOCK_FAIL );
    CHECK( last_error(&sock, &detail) == EBISU_SOCK_ERROR_CONNECT );

    // Done, a lookup isn't waited for again: the next is one of its own.
    gate.close();
    const int done = gate.lookups();
    CHECK( connect_within(&sock, 1, "a.lookup-gate.invalid", port) == EBISU_SOCK_FAIL );
    CHECK( last_error(&sock, &detail) == EBISU_SOCK_ERROR_TIMEOUT );
    CHECK( gate.lookups() - done == 1 );
}

TEST_CASE( "OpenSSL sockets waiting on a running lookup take its addresses when it ends" ) {
    const test_sockets::refusing_port refusing;
    REQUIRE( refusing.s != test_sockets::no_socket );
    const uint16_t port = refusing.port;
    ClosedGate gate;
    const int before = gate.lookups();
    ebisu_openssl_socket_t first;
    CHECK( connect_within(&first, 1, "c.lookup-gate.invalid", port) == EBISU_SOCK_FAIL );

    // Sockets of other tasks, which wait for the lookup the first gave up on.
    const int count = 4;
    std::vector<ebisu_sock_code_t> codes(count, EBISU_SOCK_OK);
    std::vector<ebisu_sock_error_t> errors(count, EBISU_SOCK_ERROR_NONE);
    std::vector<std::thread> tasks;
    auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < count; ++i) {
        tasks.emplace_back([&codes, &errors, i, port] {
            ebisu_openssl_socket_t sock;
            codes[i] = connect_within(&sock, 10, "c.lookup-gate.invalid", port);
            long detail = 0;
            errors[i] = sock.base.ops->last_error(&sock.base, &detail);
        });
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    CHECK( gate.lookups() - before == 1 );
    gate.open();
    for (auto& task : tasks) {
        task.join();
    }
    auto elapsed = std::chrono::steady_clock::now() - start;
    for (int i = 0; i < count; ++i) {
        INFO( "task " << i );
        CHECK( codes[i] == EBISU_SOCK_FAIL );
        CHECK( errors[i] == EBISU_SOCK_ERROR_CONNECT );
    }
    CHECK( std::chrono::duration_cast<std::chrono::seconds>(elapsed).count() < 8 );
}

namespace {

ebisu_sock_code_t connect_by_address(ebisu_openssl_socket_t* sock, const LocalServer& server)
{
    return sock->base.ops->connect(&sock->base, "127.0.0.1", server.port);
}

bool logged(const test_callbacks::LoggerCtx& log, ebisu_log_level_t level, const std::string& part)
{
    for (const auto& m : log.lines) {
        if (m.first == level && m.second.find(part) != std::string::npos) {
            return true;
        }
    }
    return false;
}

}

// The server's certificate is for localhost, self-signed, and the server is
// reached at 127.0.0.1, a name it isn't issued for.
TEST_CASE( "The OpenSSL socket checks the server's certificate as its configuration says" ) {
    LocalServer server;
    REQUIRE( server.listening );
    CaFile ca;
    test_callbacks::LoggerCtx log;
    ebisu_openssl_socket_t sock;
    ebisu_openssl_socket_init(&sock, 5, 5);
    ebisu_openssl_socket_set_logger(&sock, log.get());
    long detail = 0;

    SECTION("in full, by default: its name too") {
        ebisu_openssl_tls_t tls;
        REQUIRE( ebisu_openssl_tls_init(&tls, ca.path, nullptr, nullptr) );
        ebisu_openssl_socket_set_tls(&sock, &tls);
        CHECK( connect_by_address(&sock, server) == EBISU_SOCK_FAIL );
        CHECK( last_error(&sock, &detail) == EBISU_SOCK_ERROR_VERIFY );
        CHECK( detail == X509_V_ERR_IP_ADDRESS_MISMATCH );
        REQUIRE( ebisu_openssl_tls_set_verify(&tls, EBISU_TLS_VERIFY_FULL, nullptr) );
        CHECK( connect_by_address(&sock, server) == EBISU_SOCK_FAIL );
        ebisu_openssl_tls_free(&tls);
    }

    SECTION("its chain without its name") {
        ebisu_openssl_tls_t tls;
        REQUIRE( ebisu_openssl_tls_init(&tls, ca.path, nullptr, nullptr) );
        REQUIRE( ebisu_openssl_tls_set_verify(&tls, EBISU_TLS_VERIFY_CHAIN, nullptr) );
        ebisu_openssl_socket_set_tls(&sock, &tls);
        REQUIRE( connect_by_address(&sock, server) == EBISU_SOCK_OK );
        CHECK( sock.base.ops->close(&sock.base) == EBISU_SOCK_OK );
        CHECK_FALSE( logged(log, EBISU_LOG_WARNING, "without verifying") );
        ebisu_openssl_tls_free(&tls);

        // Still to a CA certificate trusted.
        REQUIRE( ebisu_openssl_tls_init(&tls, nullptr, nullptr, nullptr) );
        REQUIRE( ebisu_openssl_tls_set_verify(&tls, EBISU_TLS_VERIFY_CHAIN, nullptr) );
        CHECK( connect_by_address(&sock, server) == EBISU_SOCK_FAIL );
        CHECK( last_error(&sock, &detail) == EBISU_SOCK_ERROR_VERIFY );
        CHECK( detail == X509_V_ERR_DEPTH_ZERO_SELF_SIGNED_CERT );
        ebisu_openssl_tls_free(&tls);
    }

    SECTION("pinned, its certificate or its public key, with no CA certificate of its") {
        for (const std::vector<unsigned char>& pin :
                { certificate_pin(server_certificate()), public_key_pin(server_certificate()) }) {
            ebisu_openssl_tls_t tls;
            REQUIRE( ebisu_openssl_tls_init(&tls, nullptr, nullptr, nullptr) );
            REQUIRE( ebisu_openssl_tls_set_verify(&tls, EBISU_TLS_VERIFY_PIN, pin.data()) );
            ebisu_openssl_socket_set_tls(&sock, &tls);
            REQUIRE( connect_by_address(&sock, server) == EBISU_SOCK_OK );
            CHECK( sock.base.ops->close(&sock.base) == EBISU_SOCK_OK );
            ebisu_openssl_tls_free(&tls);
        }
    }

    SECTION("pinned, and another certificate refused") {
        std::vector<unsigned char> pin = certificate_pin(server_certificate());
        pin[0] ^= 1;
        ebisu_openssl_tls_t tls;
        REQUIRE( ebisu_openssl_tls_init(&tls, ca.path, nullptr, nullptr) );
        REQUIRE( ebisu_openssl_tls_set_verify(&tls, EBISU_TLS_VERIFY_PIN, pin.data()) );
        ebisu_openssl_socket_set_tls(&sock, &tls);
        // At localhost, which its chain and its name would have passed.
        CHECK( connect_to(&sock, server) == EBISU_SOCK_FAIL );
        CHECK( last_error(&sock, &detail) == EBISU_SOCK_ERROR_VERIFY );
        CHECK( detail == X509_V_ERR_CERT_REJECTED );
#ifndef EBISU_NO_LOG
        CHECK( logged(log, EBISU_LOG_ERROR, "neither it nor its public key has the pin") );
#endif
        ebisu_openssl_tls_free(&tls);
    }

    SECTION("pinned, whatever its dates") {
        X509* expired = issue_certificate(server_key(), -7200, -3600);
        REQUIRE( SSL_CTX_use_certificate(server.ctx, expired) == 1 );
        ebisu_openssl_tls_t tls;
        REQUIRE( ebisu_openssl_tls_init(&tls, nullptr, nullptr, nullptr) );
        REQUIRE( ebisu_openssl_tls_set_verify(&tls, EBISU_TLS_VERIFY_PIN,
                    certificate_pin(expired).data()) );
        ebisu_openssl_socket_set_tls(&sock, &tls);
        REQUIRE( connect_by_address(&sock, server) == EBISU_SOCK_OK );
        CHECK( sock.base.ops->close(&sock.base) == EBISU_SOCK_OK );
        ebisu_openssl_tls_free(&tls);
        X509_free(expired);
    }

    SECTION("not at all, with a warning on each connection") {
        ebisu_openssl_tls_t tls;
        REQUIRE( ebisu_openssl_tls_init(&tls, nullptr, nullptr, nullptr) );
        REQUIRE( ebisu_openssl_tls_set_verify(&tls, EBISU_TLS_VERIFY_NONE, nullptr) );
        ebisu_openssl_socket_set_tls(&sock, &tls);
        for (int i = 0; i < 2; ++i) {
            REQUIRE( connect_by_address(&sock, server) == EBISU_SOCK_OK );
            CHECK( sock.base.ops->close(&sock.base) == EBISU_SOCK_OK );
        }
#ifndef EBISU_NO_LOG
        int warnings = 0;
        for (const auto& m : log.lines) {
            if (m.first == EBISU_LOG_WARNING &&
                    m.second == "connected to 127.0.0.1 without verifying its certificate.") {
                ++warnings;
            }
        }
        CHECK( warnings == 2 );
#endif
        ebisu_openssl_tls_free(&tls);
    }
}

// close used to shut down, free and close what the socket held, whether or
// not it had a connection: NULL on a socket never connected, and the last
// connection's SSL, freed already, and descriptor, maybe another's by then, on
// one used again. A close after a connect that failed was one, or a close
// twice; khc and the MQTT task close only a connection made.
TEST_CASE( "The OpenSSL socket's close does nothing without a connection" ) {
    LocalServer server;
    REQUIRE( server.listening );
    CaFile ca;
    test_callbacks::LoggerCtx log;
    ebisu_openssl_tls_t tls;
    REQUIRE( ebisu_openssl_tls_init(&tls, ca.path, nullptr, nullptr) );
    ebisu_openssl_socket_t sock;
    ebisu_openssl_socket_init(&sock, 5, 5);
    ebisu_openssl_socket_set_logger(&sock, log.get());
    // In full, the server's certificate, which isn't for the address
    // connected to, is refused; its chain alone is taken.
    ebisu_openssl_socket_set_tls(&sock, &tls);
    ebisu_socket_t* base = &sock.base;

    SECTION("never connected") {
        CHECK( base->ops->close(base) == EBISU_SOCK_OK );
    }
    SECTION("a connect that failed, never connected before") {
        REQUIRE( connect_by_address(&sock, server) == EBISU_SOCK_FAIL );
        CHECK( base->ops->close(base) == EBISU_SOCK_OK );
    }
    SECTION("a connect that failed, after a connection closed") {
        REQUIRE( ebisu_openssl_tls_set_verify(&tls, EBISU_TLS_VERIFY_CHAIN, nullptr) );
        REQUIRE( connect_by_address(&sock, server) == EBISU_SOCK_OK );
        CHECK( base->ops->close(base) == EBISU_SOCK_OK );
        // The lowest descriptor free, which the connection's was.
        int other = open("/dev/null", O_RDONLY);
        REQUIRE( other >= 0 );
        REQUIRE( ebisu_openssl_tls_set_verify(&tls, EBISU_TLS_VERIFY_FULL, nullptr) );
        REQUIRE( connect_by_address(&sock, server) == EBISU_SOCK_FAIL );
        CHECK( base->ops->close(base) == EBISU_SOCK_OK );
        CHECK( fcntl(other, F_GETFD) != -1 );
        close(other);

        // And connects again.
        REQUIRE( ebisu_openssl_tls_set_verify(&tls, EBISU_TLS_VERIFY_CHAIN, nullptr) );
        REQUIRE( connect_by_address(&sock, server) == EBISU_SOCK_OK );
        CHECK( base->ops->close(base) == EBISU_SOCK_OK );
    }
    SECTION("closed already") {
        REQUIRE( ebisu_openssl_tls_set_verify(&tls, EBISU_TLS_VERIFY_CHAIN, nullptr) );
        REQUIRE( connect_by_address(&sock, server) == EBISU_SOCK_OK );
        CHECK( base->ops->close(base) == EBISU_SOCK_OK );
        CHECK( base->ops->close(base) == EBISU_SOCK_OK );
    }
    CHECK( sock.ssl == nullptr );
    CHECK( sock.socket == -1 );
    CHECK_FALSE( logged(log, EBISU_LOG_ERROR, "shutdown") );
    CHECK_FALSE( logged(log, EBISU_LOG_ERROR, "failed to close") );
    ebisu_openssl_tls_free(&tls);
}

namespace {

// An option of the socket's connection, as getsockopt() reads it, or -1.
long option_of(const ebisu_openssl_socket_t& sock, int level, int name)
{
    int value = 0;
    socklen_t len = sizeof(value);
    if (getsockopt(sock.socket, level, name, &value, &len) != 0) {
        return -1;
    }
    return value;
}

}

TEST_CASE( "The OpenSSL socket checks an idle connection, and sends at once, when asked" ) {
    LocalServer server;
    REQUIRE( server.listening );
    CaFile ca;
    test_callbacks::LoggerCtx log;
    ebisu_openssl_tls_t tls;
    REQUIRE( ebisu_openssl_tls_init(&tls, ca.path, nullptr, nullptr) );
    REQUIRE( ebisu_openssl_tls_set_verify(&tls, EBISU_TLS_VERIFY_CHAIN, nullptr) );
    ebisu_openssl_socket_t sock;
    ebisu_openssl_socket_init(&sock, 5, 5);
    ebisu_openssl_socket_set_logger(&sock, log.get());
    ebisu_openssl_socket_set_tls(&sock, &tls);
#if defined(TCP_KEEPIDLE)
    const int idle_option = TCP_KEEPIDLE;
#elif defined(TCP_KEEPALIVE)
    const int idle_option = TCP_KEEPALIVE;
#endif

    REQUIRE( connect_by_address(&sock, server) == EBISU_SOCK_OK );
    CHECK( option_of(sock, SOL_SOCKET, SO_KEEPALIVE) == 0 );
    CHECK( option_of(sock, IPPROTO_TCP, TCP_NODELAY) == 0 );
    // From the next connect.
    ebisu_openssl_socket_set_keepalive(&sock, 30, 5, 4);
    ebisu_openssl_socket_set_nodelay(&sock, true);
    CHECK( option_of(sock, SOL_SOCKET, SO_KEEPALIVE) == 0 );
    REQUIRE( sock.base.ops->close(&sock.base) == EBISU_SOCK_OK );

    REQUIRE( connect_by_address(&sock, server) == EBISU_SOCK_OK );
    CHECK( option_of(sock, SOL_SOCKET, SO_KEEPALIVE) != 0 );
    CHECK( option_of(sock, IPPROTO_TCP, idle_option) == 30 );
    CHECK( option_of(sock, IPPROTO_TCP, TCP_KEEPINTVL) == 5 );
    CHECK( option_of(sock, IPPROTO_TCP, TCP_KEEPCNT) == 4 );
    CHECK( option_of(sock, IPPROTO_TCP, TCP_NODELAY) != 0 );
    CHECK_FALSE( logged(log, EBISU_LOG_WARNING, "failed to set") );
    REQUIRE( sock.base.ops->close(&sock.base) == EBISU_SOCK_OK );

    ebisu_openssl_socket_set_keepalive(&sock, 0, 5, 4);
    ebisu_openssl_socket_set_nodelay(&sock, false);
    REQUIRE( connect_by_address(&sock, server) == EBISU_SOCK_OK );
    CHECK( option_of(sock, SOL_SOCKET, SO_KEEPALIVE) == 0 );
    CHECK( option_of(sock, IPPROTO_TCP, TCP_NODELAY) == 0 );
    REQUIRE( sock.base.ops->close(&sock.base) == EBISU_SOCK_OK );
    ebisu_openssl_tls_free(&tls);
}

// A session resumed has no certificate to check: those kept under a mode that
// checked less would let the next connection skip the check.
TEST_CASE( "A TLS configuration checks in full again once set to, with no session kept" ) {
    LocalServer server(AF_INET, true);
    REQUIRE( server.listening );
    ebisu_openssl_tls_t tls;
    REQUIRE( ebisu_openssl_tls_init(&tls, nullptr, nullptr, nullptr) );
    REQUIRE( ebisu_openssl_tls_set_verify(&tls, EBISU_TLS_VERIFY_NONE, nullptr) );
    ebisu_openssl_socket_t sock;
    ebisu_openssl_socket_init(&sock, 5, 5);
    ebisu_openssl_socket_set_tls(&sock, &tls);
    CHECK_FALSE( connect_resumed(&sock, server) );
    CHECK( connect_resumed(&sock, server) );

    REQUIRE( ebisu_openssl_tls_set_verify(&tls, EBISU_TLS_VERIFY_FULL, nullptr) );
    CHECK( connect_to(&sock, server) == EBISU_SOCK_FAIL );
    long detail = 0;
    CHECK( last_error(&sock, &detail) == EBISU_SOCK_ERROR_VERIFY );
    ebisu_openssl_tls_free(&tls);
}

TEST_CASE( "A TLS configuration refuses a mode it can't take, as it was" ) {
    LocalServer server;
    REQUIRE( server.listening );
    CaFile ca;
    ebisu_openssl_tls_t tls;
    REQUIRE( ebisu_openssl_tls_init(&tls, ca.path, nullptr, nullptr) );
    CHECK_FALSE( ebisu_openssl_tls_set_verify(&tls, EBISU_TLS_VERIFY_PIN, nullptr) );
    CHECK_FALSE( ebisu_openssl_tls_set_verify(&tls, (ebisu_tls_verify_t)42, nullptr) );
    // Still in full: by name, at localhost.
    ebisu_openssl_socket_t sock;
    ebisu_openssl_socket_init(&sock, 5, 5);
    ebisu_openssl_socket_set_tls(&sock, &tls);
    REQUIRE( connect_to(&sock, server) == EBISU_SOCK_OK );
    CHECK( sock.base.ops->close(&sock.base) == EBISU_SOCK_OK );
    CHECK( connect_by_address(&sock, server) == EBISU_SOCK_FAIL );
    ebisu_openssl_tls_free(&tls);

    ebisu_openssl_tls_t unset;
    CHECK_FALSE( ebisu_openssl_tls_init(&unset, "/nonexistent/ca.pem", nullptr, nullptr) );
    CHECK_FALSE( ebisu_openssl_tls_set_verify(&unset, EBISU_TLS_VERIFY_NONE, nullptr) );
}


// The port takes TLS 1.2 or later, with ECDHE or DHE and AES-GCM or
// ChaCha20-Poly1305. A server that takes only older ones answered with
// OpenSSL's text alone, such as "tlsv1 alert protocol version".
TEST_CASE( "The OpenSSL socket says when the server has no TLS version or suite in common with it" ) {
    CaFile ca;
    struct Case {
        const char* what;
        int version;
        const char* ciphers;
    };
    const Case cases[] = {
        { "TLS 1.0 only", TLS1_VERSION, "AES128-SHA" },
        { "TLS 1.1 only", TLS1_1_VERSION, "AES128-SHA" },
        { "TLS 1.2 with neither forward secrecy nor AEAD", TLS1_2_VERSION, "AES128-SHA" },
        { "TLS 1.2 without forward secrecy", TLS1_2_VERSION, "AES128-GCM-SHA256" },
        { "TLS 1.2 without AEAD", TLS1_2_VERSION, "ECDHE-RSA-AES128-SHA" },
    };
    for (const Case& c : cases) {
        CAPTURE( c.what );
        LocalServer server(AF_INET, false, c.version, c.ciphers);
        REQUIRE( server.listening );
        test_callbacks::LoggerCtx log;
        ebisu_openssl_tls_t tls;
        REQUIRE( ebisu_openssl_tls_init(&tls, ca.path, nullptr, nullptr) );
        REQUIRE( ebisu_openssl_tls_set_verify(&tls, EBISU_TLS_VERIFY_CHAIN, nullptr) );
        ebisu_openssl_socket_t sock;
        ebisu_openssl_socket_init(&sock, 5, 5);
        ebisu_openssl_socket_set_logger(&sock, log.get());
        ebisu_openssl_socket_set_tls(&sock, &tls);
        CHECK( connect_by_address(&sock, server) == EBISU_SOCK_FAIL );
        long detail = 0;
        CHECK( last_error(&sock, &detail) == EBISU_SOCK_ERROR_TLS_MISMATCH );
        CHECK( detail != 0 );
        CAPTURE( ERR_GET_REASON((unsigned long)detail) );
#ifdef EBISU_NO_LOG
        CHECK( log.lines.empty() );
#else
        CHECK( logged(log, EBISU_LOG_ERROR, "failed to connect") );
        CHECK( logged(log, EBISU_LOG_ERROR,
                "127.0.0.1 may take only TLS older than 1.2, or TLS 1.2 without ECDHE or DHE "
                "with AES-GCM or ChaCha20-Poly1305, which this port needs.") );
#endif
        CHECK( sock.base.ops->close(&sock.base) == EBISU_SOCK_OK );
        ebisu_openssl_tls_free(&tls);
    }

    test_callbacks::LoggerCtx log;
    ebisu_openssl_tls_t tls;
    REQUIRE( ebisu_openssl_tls_init(&tls, ca.path, nullptr, nullptr) );
    REQUIRE( ebisu_openssl_tls_set_verify(&tls, EBISU_TLS_VERIFY_CHAIN, nullptr) );
    ebisu_openssl_socket_t sock;
    ebisu_openssl_socket_init(&sock, 5, 5);
    ebisu_openssl_socket_set_logger(&sock, log.get());
    ebisu_openssl_socket_set_tls(&sock, &tls);
    long detail = 0;

    SECTION("for each alert that says so, and no other") {
        // handshake_failure, protocol_version, insufficient_security; and
        // internal_error, which doesn't.
        for (int description : { 40, 70, 71, 80 }) {
            CAPTURE( description );
            PlainServer alerting(fatal_alert((unsigned char)description));
            CHECK( sock.base.ops->connect(&sock.base, "127.0.0.1", alerting.port) == EBISU_SOCK_FAIL );
            CHECK( last_error(&sock, &detail) ==
                    (description == 80 ? EBISU_SOCK_ERROR_TLS : EBISU_SOCK_ERROR_TLS_MISMATCH) );
            CHECK( ERR_GET_REASON((unsigned long)detail) == 1000 + description );
        }
    }
    SECTION("for a server that answers in TLS 1.0, which OpenSSL refuses itself") {
        PlainServer old(std::string((const char*)TLS10_SERVER_HELLO, sizeof(TLS10_SERVER_HELLO)));
        CHECK( sock.base.ops->connect(&sock.base, "127.0.0.1", old.port) == EBISU_SOCK_FAIL );
        CHECK( last_error(&sock, &detail) == EBISU_SOCK_ERROR_TLS_MISMATCH );
        CAPTURE( ERR_GET_REASON((unsigned long)detail) );
#ifndef EBISU_NO_LOG
        CHECK( logged(log, EBISU_LOG_ERROR, "may take only") );
#endif
    }
    SECTION("but not for a server that isn't TLS") {
        PlainServer plain;
        CHECK( sock.base.ops->connect(&sock.base, "127.0.0.1", plain.port) == EBISU_SOCK_FAIL );
        CHECK( last_error(&sock, &detail) == EBISU_SOCK_ERROR_TLS );
        CAPTURE( ERR_GET_REASON((unsigned long)detail) );
        CHECK( ERR_GET_REASON((unsigned long)detail) != 0 );
        CHECK_FALSE( logged(log, EBISU_LOG_ERROR, "may take only") );
    }
    SECTION("nor for one that has both") {
        LocalServer server(AF_INET, false, TLS1_2_VERSION, nullptr);
        REQUIRE( connect_by_address(&sock, server) == EBISU_SOCK_OK );
        CHECK( sock.base.ops->close(&sock.base) == EBISU_SOCK_OK );
    }
    SECTION("nor for a certificate refused") {
        REQUIRE( ebisu_openssl_tls_set_verify(&tls, EBISU_TLS_VERIFY_FULL, nullptr) );
        LocalServer server;
        CHECK( connect_by_address(&sock, server) == EBISU_SOCK_FAIL );
        CHECK( last_error(&sock, &detail) == EBISU_SOCK_ERROR_VERIFY );
        CHECK_FALSE( logged(log, EBISU_LOG_ERROR, "may take only") );
    }
    ebisu_openssl_tls_free(&tls);
}

// OpenSSL 4.1 matches the host against the certificate's DNS subjectAltNames
// alone. Earlier versions take its commonName for one that has none.
TEST_CASE( "The OpenSSL socket takes a host's commonName for its name only before OpenSSL 4.1" ) {
    static X509* cn_only = issue_certificate(server_key(), 0, 3600, false);
    LocalServer server;
    REQUIRE( server.listening );
    REQUIRE( SSL_CTX_use_certificate(server.ctx, cn_only) == 1 );
    CaFile ca(cn_only);
    ebisu_openssl_tls_t tls;
    REQUIRE( ebisu_openssl_tls_init(&tls, ca.path, nullptr, nullptr) );
    ebisu_openssl_socket_t sock;
    ebisu_openssl_socket_init(&sock, 5, 5);
    ebisu_openssl_socket_set_tls(&sock, &tls);
    long detail = 0;
#if (OPENSSL_VERSION_NUMBER >= 0x40100000L)
    CHECK( connect_to(&sock, server) == EBISU_SOCK_FAIL );
    CHECK( last_error(&sock, &detail) == EBISU_SOCK_ERROR_VERIFY );
    CHECK( detail == X509_V_ERR_HOSTNAME_MISMATCH );
#else
    CHECK( connect_to(&sock, server) == EBISU_SOCK_OK );
    (void)detail;
#endif
    CHECK( sock.base.ops->close(&sock.base) == EBISU_SOCK_OK );
    ebisu_openssl_tls_free(&tls);
}

namespace {

// The server name of the last ClientHello a server of this file took, or
// "none" for a ClientHello without one.
std::string sni_seen;

int note_sni(SSL* ssl, int*, void*)
{
    const char* name = SSL_get_servername(ssl, TLSEXT_NAMETYPE_host_name);
    sni_seen = name != nullptr ? name : "none";
    return SSL_TLSEXT_ERR_OK;
}

// What connecting to host at the server gives, in full verification, with
// the server's certificate cert, which is its own CA.
ebisu_sock_error_t connect_in_full(X509* cert, int family, const char* host, long* out_detail)
{
    *out_detail = 0;
    sni_seen = "no handshake";
    LocalServer server(family);
    REQUIRE( server.listening );
    REQUIRE( SSL_CTX_use_certificate(server.ctx, cert) == 1 );
    REQUIRE( SSL_CTX_set_tlsext_servername_callback(server.ctx, note_sni) == 1 );
    CaFile ca(cert);
    ebisu_openssl_tls_t tls;
    REQUIRE( ebisu_openssl_tls_init(&tls, ca.path, nullptr, nullptr) );
    ebisu_openssl_socket_t sock;
    ebisu_openssl_socket_init(&sock, 5, 5);
    ebisu_openssl_socket_set_tls(&sock, &tls);
    ebisu_sock_error_t error = EBISU_SOCK_ERROR_NONE;
    if (sock.base.ops->connect(&sock.base, host, server.port) != EBISU_SOCK_OK) {
        error = last_error(&sock, out_detail);
    }
    CHECK( sock.base.ops->close(&sock.base) == EBISU_SOCK_OK );
    ebisu_openssl_tls_free(&tls);
    return error;
}

}

// A certificate names the addresses it is issued for apart from the names:
// in subjectAltNames of a kind of their own. And a ClientHello's server name
// is a name, never an address (RFC 6066, section 3).
TEST_CASE( "The OpenSSL socket checks a host given as an address against the certificate's addresses" ) {
    long detail = 0;

    SECTION("an IPv4 address the certificate is issued for") {
        static X509* cert = issue_certificate(server_key(), 0, 3600, true, "IP:127.0.0.1");
        CHECK( connect_in_full(cert, AF_INET, "127.0.0.1", &detail) == EBISU_SOCK_ERROR_NONE );
        CHECK( sni_seen == "none" );
        // In the other forms getaddrinfo() takes.
        CHECK( connect_in_full(cert, AF_INET, "127.1", &detail) == EBISU_SOCK_ERROR_NONE );
        CHECK( sni_seen == "none" );
        CHECK( connect_in_full(cert, AF_INET, "0x7f000001", &detail) == EBISU_SOCK_ERROR_NONE );
        CHECK( sni_seen == "none" );
    }
    SECTION("an IPv6 address the certificate is issued for, however it is written") {
        static X509* cert = issue_certificate(server_key(), 0, 3600, true, "IP:::1");
        LocalServer probe(AF_INET6);
        if (!probe.listening) {
            WARN( "no IPv6 loopback: skipped" );
        } else {
            CHECK( connect_in_full(cert, AF_INET6, "::1", &detail) == EBISU_SOCK_ERROR_NONE );
            CHECK( sni_seen == "none" );
            CHECK( connect_in_full(cert, AF_INET6, "0:0:0:0:0:0:0:1", &detail) == EBISU_SOCK_ERROR_NONE );
            CHECK( sni_seen == "none" );
            // With a scope, which a certificate has none of.
            CHECK( connect_in_full(cert, AF_INET6, "::1%1", &detail) == EBISU_SOCK_ERROR_NONE );
            CHECK( sni_seen == "none" );
        }
    }
    SECTION("an address the certificate isn't issued for") {
        static X509* cert = issue_certificate(server_key(), 0, 3600, true, "IP:127.0.0.2");
        CHECK( connect_in_full(cert, AF_INET, "127.0.0.1", &detail) == EBISU_SOCK_ERROR_VERIFY );
        CHECK( detail == X509_V_ERR_IP_ADDRESS_MISMATCH );
        CHECK( sni_seen == "none" );
    }
    SECTION("an address the certificate has as a name, which is no address") {
        static X509* cert = issue_certificate(server_key(), 0, 3600, true, "DNS:127.0.0.1");
        CHECK( connect_in_full(cert, AF_INET, "127.0.0.1", &detail) == EBISU_SOCK_ERROR_VERIFY );
        CHECK( detail == X509_V_ERR_IP_ADDRESS_MISMATCH );
    }
    SECTION("a name, as before: sent to the server, and checked against the names") {
        static X509* cert = issue_certificate(server_key(), 0, 3600, true,
                "DNS:localhost,IP:127.0.0.1");
        CHECK( connect_in_full(cert, AF_INET, "localhost", &detail) == EBISU_SOCK_ERROR_NONE );
        CHECK( sni_seen == "localhost" );
        // With a name of another host, for no version of OpenSSL to take the
        // commonName, which is localhost.
        static X509* other = issue_certificate(server_key(), 0, 3600, true,
                "DNS:other.invalid,IP:127.0.0.1");
        CHECK( connect_in_full(other, AF_INET, "localhost", &detail) == EBISU_SOCK_ERROR_VERIFY );
        CHECK( detail == X509_V_ERR_HOSTNAME_MISMATCH );
        CHECK( sni_seen == "localhost" );
    }
}

namespace {

const long DAY = 86400;

// What connecting to localhost at a server of cert gives, checked at clock's
// time as mode says, with ca for the CA certificate.
ebisu_sock_error_t connect_at(ebisu_clock_t* clock, X509* cert, EVP_PKEY* key, X509* ca_cert,
        ebisu_tls_verify_t mode, long* out_detail)
{
    *out_detail = 0;
    LocalServer server;
    REQUIRE( server.listening );
    REQUIRE( SSL_CTX_use_certificate(server.ctx, cert) == 1 );
    REQUIRE( SSL_CTX_use_PrivateKey(server.ctx, key) == 1 );
    CaFile ca(ca_cert);
    ebisu_openssl_tls_t tls;
    REQUIRE( ebisu_openssl_tls_init(&tls, ca.path, nullptr, nullptr) );
    REQUIRE( ebisu_openssl_tls_set_verify(&tls, mode, nullptr) );
    ebisu_openssl_socket_t sock;
    ebisu_openssl_socket_init(&sock, 5, 5);
    ebisu_openssl_socket_set_tls(&sock, &tls);
    ebisu_openssl_socket_set_clock(&sock, clock);
    ebisu_sock_error_t error = EBISU_SOCK_ERROR_NONE;
    if (connect_to(&sock, server) != EBISU_SOCK_OK) {
        error = last_error(&sock, out_detail);
    }
    CHECK( sock.base.ops->close(&sock.base) == EBISU_SOCK_OK );
    ebisu_openssl_tls_free(&tls);
    return error;
}

// A certificate that is its own CA's.
ebisu_sock_error_t connect_at(ebisu_clock_t* clock, X509* cert, long* out_detail)
{
    return connect_at(clock, cert, server_key(), cert, EBISU_TLS_VERIFY_FULL, out_detail);
}

}

TEST_CASE( "The OpenSSL socket checks the certificates' dates at the clock's time" ) {
    const int64_t now = (int64_t)time(nullptr);
    ebisu_server_clock_t clock;
    REQUIRE( ebisu_server_clock_init(&clock, ebisu_posix_system()) );
    static X509* expired = issue_certificate(server_key(), -60 * DAY, -30 * DAY);
    static X509* not_yet = issue_certificate(server_key(), 30 * DAY, 60 * DAY);
    long detail = 0;
    int64_t time_now = 0;

    SECTION("an expired one, at a time the clock has, is refused") {
        REQUIRE( ebisu_server_clock_set_time(&clock, now) );
        CHECK( connect_at(&clock.base, expired, &detail) == EBISU_SOCK_ERROR_VERIFY );
        CHECK( detail == X509_V_ERR_CERT_HAS_EXPIRED );
        CHECK( ebisu_clock_get_time(&clock.base, &time_now) );
    }
    SECTION("an expired one, before the clock's floor, is refused") {
        ebisu_server_clock_set_floor(&clock, now);
        CHECK( connect_at(&clock.base, expired, &detail) == EBISU_SOCK_ERROR_VERIFY );
        CHECK( detail == X509_V_ERR_CERT_HAS_EXPIRED );
    }
    SECTION("one not valid yet, at a time the clock has, is refused, and the time forgotten") {
        REQUIRE( ebisu_server_clock_set_time(&clock, now) );
        CHECK( connect_at(&clock.base, not_yet, &detail) == EBISU_SOCK_ERROR_VERIFY );
        CHECK( detail == X509_V_ERR_CERT_NOT_YET_VALID );
        CHECK_FALSE( ebisu_clock_get_time(&clock.base, &time_now) );
        // At the lower bound that leaves, the next connection goes through.
        CHECK( connect_at(&clock.base, not_yet, &detail) == EBISU_SOCK_ERROR_NONE );
    }
    SECTION("one not valid yet, with only the clock's floor, which it may have been issued since, is taken") {
        ebisu_server_clock_set_floor(&clock, now);
        CHECK( connect_at(&clock.base, not_yet, &detail) == EBISU_SOCK_ERROR_NONE );
    }
    SECTION("one not valid yet at the system's time, valid at the clock's, is taken") {
        REQUIRE( ebisu_server_clock_set_time(&clock, now + 45 * DAY) );
        CHECK( connect_at(&clock.base, not_yet, &detail) == EBISU_SOCK_ERROR_NONE );
        CHECK( ebisu_clock_get_time(&clock.base, &time_now) );
    }
    SECTION("one not valid yet, at the system's clock's time, is refused, and the clock keeps it") {
        ebisu_clock_t* system_clock = ebisu_system_clock(ebisu_posix_system());
        CHECK( connect_at(system_clock, not_yet, &detail) == EBISU_SOCK_ERROR_VERIFY );
        CHECK( detail == X509_V_ERR_CERT_NOT_YET_VALID );
        CHECK( ebisu_clock_get_time(system_clock, &time_now) );
    }
    // A certificate refused for more than its dates says nothing of the time:
    // anyone can make one of any dates.
    SECTION("one not valid yet that the CA doesn't lead to is refused, and the clock keeps its time") {
        static EVP_PKEY* stranger = generate_key();
        static X509* strange = issue_certificate(stranger, 30 * DAY, 60 * DAY);
        REQUIRE( ebisu_server_clock_set_time(&clock, now) );
        CHECK( connect_at(&clock.base, strange, stranger, server_certificate(),
                    EBISU_TLS_VERIFY_FULL, &detail) == EBISU_SOCK_ERROR_VERIFY );
        CHECK( detail != X509_V_ERR_CERT_NOT_YET_VALID );
        CHECK( ebisu_clock_get_time(&clock.base, &time_now) );
    }
    SECTION("one not valid yet for another host is refused, and the clock keeps its time") {
        static X509* other = issue_certificate(server_key(), 30 * DAY, 60 * DAY, true,
                "DNS:other.invalid");
        REQUIRE( ebisu_server_clock_set_time(&clock, now) );
        CHECK( connect_at(&clock.base, other, &detail) == EBISU_SOCK_ERROR_VERIFY );
        CHECK( detail == X509_V_ERR_HOSTNAME_MISMATCH );
        CHECK( ebisu_clock_get_time(&clock.base, &time_now) );
    }
    SECTION("one not valid yet for another host, with the host not checked, is refused, and the time forgotten") {
        static X509* other = issue_certificate(server_key(), 30 * DAY, 60 * DAY, true,
                "DNS:other.invalid");
        REQUIRE( ebisu_server_clock_set_time(&clock, now) );
        CHECK( connect_at(&clock.base, other, server_key(), other, EBISU_TLS_VERIFY_CHAIN,
                    &detail) == EBISU_SOCK_ERROR_VERIFY );
        CHECK( detail == X509_V_ERR_CERT_NOT_YET_VALID );
        CHECK_FALSE( ebisu_clock_get_time(&clock.base, &time_now) );
    }
}

TEST_CASE( "The OpenSSL socket gives the TLS version and cipher suite its connection negotiated" ) {
    CaFile ca;
    ebisu_openssl_tls_t tls;
    REQUIRE( ebisu_openssl_tls_init(&tls, ca.path, nullptr, nullptr) );
    REQUIRE( ebisu_openssl_tls_set_verify(&tls, EBISU_TLS_VERIFY_CHAIN, nullptr) );
    ebisu_openssl_socket_t sock;
    ebisu_openssl_socket_init(&sock, 5, 5);
    ebisu_openssl_socket_set_tls(&sock, &tls);
    CHECK( ebisu_openssl_socket_get_protocol(&sock) == nullptr );
    CHECK( ebisu_openssl_socket_get_cipher(&sock) == nullptr );

    SECTION("TLS 1.2, with one of the port's suites") {
        LocalServer server(AF_INET, false, TLS1_2_VERSION, nullptr);
        REQUIRE( server.listening );
        REQUIRE( SSL_CTX_set_cipher_list(server.ctx, "ECDHE-RSA-AES128-GCM-SHA256") == 1 );
        REQUIRE( connect_by_address(&sock, server) == EBISU_SOCK_OK );
        REQUIRE( ebisu_openssl_socket_get_protocol(&sock) != nullptr );
        CHECK( std::string(ebisu_openssl_socket_get_protocol(&sock)) == "TLSv1.2" );
        REQUIRE( ebisu_openssl_socket_get_cipher(&sock) != nullptr );
        CHECK( std::string(ebisu_openssl_socket_get_cipher(&sock)) == "ECDHE-RSA-AES128-GCM-SHA256" );
        CHECK( sock.base.ops->close(&sock.base) == EBISU_SOCK_OK );
    }
#if (OPENSSL_VERSION_NUMBER >= 0x10101000L)
    SECTION("TLS 1.3, where there is TLS 1.3") {
        LocalServer server;
        REQUIRE( server.listening );
        REQUIRE( connect_by_address(&sock, server) == EBISU_SOCK_OK );
        REQUIRE( ebisu_openssl_socket_get_protocol(&sock) != nullptr );
        CHECK( std::string(ebisu_openssl_socket_get_protocol(&sock)) == "TLSv1.3" );
        REQUIRE( ebisu_openssl_socket_get_cipher(&sock) != nullptr );
        CHECK( std::string(ebisu_openssl_socket_get_cipher(&sock)).find("TLS_") == 0 );
        CHECK( sock.base.ops->close(&sock.base) == EBISU_SOCK_OK );
    }
#endif
    SECTION("nothing after a connect that failed") {
        REQUIRE( ebisu_openssl_tls_set_verify(&tls, EBISU_TLS_VERIFY_FULL, nullptr) );
        LocalServer server;
        REQUIRE( connect_by_address(&sock, server) == EBISU_SOCK_FAIL );
    }
    // Nor once closed.
    CHECK( ebisu_openssl_socket_get_protocol(&sock) == nullptr );
    CHECK( ebisu_openssl_socket_get_cipher(&sock) == nullptr );
    ebisu_openssl_tls_free(&tls);
}

namespace {

// A CA of a name of its own, which issued no certificate of the server's. Of
// the server's key, as making one is slow, under valgrind above all: the
// local server, started before, would stop waiting for the connection.
X509* other_ca()
{
    EVP_PKEY* key = server_key();
    X509* cert = issue_certificate(key);
    X509_NAME* name = X509_NAME_new();
    REQUIRE( X509_NAME_add_entry_by_txt(name, "CN", MBSTRING_ASC,
            (const unsigned char*)"ebisu other CA", -1, -1, 0) == 1 );
    REQUIRE( X509_set_subject_name(cert, name) == 1 );
    REQUIRE( X509_set_issuer_name(cert, name) == 1 );
    X509_NAME_free(name);
    REQUIRE( X509_sign(cert, key, EVP_sha256()) > 0 );
    return cert;
}

// Sets up a configuration and a socket from options, connects to server by
// host, and closes, saying why it failed, if it did, and whether it resumed a
// session, with the configuration, if given, rather than one of its own.
ebisu_sock_error_t connect_with(const ebisu_tls_options_t& tls_options, const LocalServer& server,
        const char* host = "localhost", bool* out_resumed = nullptr,
        ebisu_openssl_tls_t* shared = nullptr)
{
    ebisu_openssl_tls_t own;
    ebisu_openssl_tls_t* tls = shared;
    if (tls == nullptr) {
        tls = &own;
        REQUIRE( ebisu_openssl_tls_init_options(tls, &tls_options, nullptr) );
        // Nothing left in OpenSSL's queue, of reading PEM to its end, for the
        // application to take for an error of its own.
        CHECK( ERR_peek_error() == 0 );
    }
    ebisu_socket_options_t options;
    ebisu_socket_options_init(&options);
    options.to_recv = 5;
    options.to_send = 5;
    ebisu_openssl_socket_t sock;
    REQUIRE( ebisu_openssl_socket_init_options(&sock, tls, &options) );
    long detail = 0;
    ebisu_sock_error_t error = EBISU_SOCK_ERROR_NONE;
    if (sock.base.ops->connect(&sock.base, host, server.port) == EBISU_SOCK_OK) {
        if (out_resumed != nullptr) {
            *out_resumed = SSL_session_reused(sock.ssl) == 1;
            char c = 0;
            size_t received = 0;
            CHECK( sock.base.ops->recv(&sock.base, &c, 1, &received) == EBISU_SOCK_OK );
        }
        sock.base.ops->close(&sock.base);
    } else {
        error = sock.base.ops->last_error(&sock.base, &detail);
        CHECK( error != EBISU_SOCK_ERROR_NONE );
    }
    if (tls == &own) {
        ebisu_openssl_tls_free(tls);
    }
    return error;
}

}

// Code that sets its configuration up from options names none of the port's
// calls: the CA certificates may be in memory, as for the mbedTLS and
// PolarSSL ports, in a file, or the system's.
TEST_CASE( "A TLS configuration takes its CA certificates from options" ) {
    static X509* other = other_ca();
    LocalServer server;
    REQUIRE( server.listening );
    ebisu_tls_options_t options;
    memset(&options, 0xa5, sizeof(options));
    ebisu_tls_options_init(&options);
    std::string ca;

    SECTION("in PEM, with its NUL") {
        ca = pem_of(server_certificate());
        options.ca = (const unsigned char*)ca.c_str();
        options.ca_size = ca.size() + 1;
        CHECK( connect_with(options, server) == EBISU_SOCK_ERROR_NONE );
    }
    SECTION("in PEM, without it") {
        ca = pem_of(server_certificate());
        options.ca = (const unsigned char*)ca.data();
        options.ca_size = ca.size();
        CHECK( connect_with(options, server) == EBISU_SOCK_ERROR_NONE );
    }
    SECTION("in PEM, among others, and the same twice") {
        ca = pem_of(other) + pem_of(server_certificate()) + pem_of(server_certificate());
        options.ca = (const unsigned char*)ca.c_str();
        options.ca_size = ca.size() + 1;
        CHECK( connect_with(options, server) == EBISU_SOCK_ERROR_NONE );
    }
    SECTION("in DER") {
        ca = der_of(server_certificate());
        options.ca = (const unsigned char*)ca.data();
        options.ca_size = ca.size();
        CHECK( connect_with(options, server) == EBISU_SOCK_ERROR_NONE );
    }
    SECTION("those alone, and not the system's") {
        ca = pem_of(other);
        options.ca = (const unsigned char*)ca.c_str();
        options.ca_size = ca.size() + 1;
        CHECK( connect_with(options, server) == EBISU_SOCK_ERROR_VERIFY );
        ERR_clear_error();
    }
    SECTION("from a file") {
        CaFile file;
        options.ca_file = file.path;
        CHECK( connect_with(options, server) == EBISU_SOCK_ERROR_NONE );
    }
    SECTION("the system's without either, which don't know the server") {
        CHECK( connect_with(options, server) == EBISU_SOCK_ERROR_VERIFY );
        ERR_clear_error();
    }
    // Nothing left of reading the PEM to its end, where it connected.
    CHECK( ERR_peek_error() == 0 );
}

TEST_CASE( "A TLS configuration refuses options it can't take" ) {
    test_callbacks::LoggerCtx logs;
    ebisu_tls_options_t options;
    ebisu_tls_options_init(&options);
    options.logger = logs.get();
    ebisu_openssl_tls_t tls;
    unsigned long error = 1;
    std::string ca = pem_of(server_certificate());
    CaFile file;
    std::string refused;

    SECTION("ca with ca_file") {
        options.ca = (const unsigned char*)ca.c_str();
        options.ca_size = ca.size() + 1;
        options.ca_file = file.path;
        refused = "ca_file";
    }
    SECTION("a pin without one") {
        options.verify = EBISU_TLS_VERIFY_PIN;
        refused = "pin";
    }
    SECTION("a mode that isn't one") {
        options.verify = (ebisu_tls_verify_t)42;
        refused = "verify";
    }
    SECTION("a resumption that isn't one") {
        options.resumption = (ebisu_tls_resumption_t)42;
        refused = "resumption";
    }
    CHECK_FALSE( ebisu_openssl_tls_init_options(&tls, &options, &error) );
    CHECK( error == 0 );
    CHECK( tls.ssl_ctx == nullptr );
#ifdef EBISU_NO_LOG
    CHECK( logs.lines.empty() );
#else
    REQUIRE( logs.lines.size() == 1 );
    CHECK( logs.lines[0].first == EBISU_LOG_ERROR );
    CHECK( logs.mentions("can't take the option " + refused + ".") );
#endif
}

TEST_CASE( "A TLS configuration fails on CA certificates it can't read" ) {
    test_callbacks::LoggerCtx logs;
    ebisu_tls_options_t options;
    ebisu_tls_options_init(&options);
    options.logger = logs.get();
    ebisu_openssl_tls_t tls;
    unsigned long error = 0;
    std::string ca = pem_of(server_certificate());

    SECTION("PEM it can't read, after PEM it can") {
        ca += "-----BEGIN CERTIFICATE-----\nAAAA\n-----END CERTIFICATE-----\n";
    }
    SECTION("bytes that are neither PEM nor DER") {
        ca = "not a certificate";
    }
    SECTION("a file that isn't there") {
        options.ca_file = "/nonexistent/ebisu_ca.pem";
        ca.clear();
    }
    if (!ca.empty()) {
        options.ca = (const unsigned char*)ca.c_str();
        options.ca_size = ca.size() + 1;
    }
    CHECK_FALSE( ebisu_openssl_tls_init_options(&tls, &options, &error) );
    CHECK( error != 0 );
    CHECK( tls.ssl_ctx == nullptr );
    CHECK( logs.lines.empty() );
    ERR_clear_error();
}

// The server's certificate is for localhost, and the server is reached at
// 127.0.0.1 too, a name it isn't issued for.
TEST_CASE( "A TLS configuration from options checks certificates and resumes sessions as asked" ) {
    LocalServer server(AF_INET, true);
    REQUIRE( server.listening );
    CaFile file;
    ebisu_tls_options_t options;
    ebisu_tls_options_init(&options);
    options.ca_file = file.path;
    bool resumed = true;

    SECTION("in full, by default") {
        CHECK( connect_with(options, server, "localhost", &resumed) == EBISU_SOCK_ERROR_NONE );
        CHECK( connect_with(options, server, "127.0.0.1") == EBISU_SOCK_ERROR_VERIFY );
    }
    SECTION("the chain alone") {
        options.verify = EBISU_TLS_VERIFY_CHAIN;
        CHECK( connect_with(options, server, "127.0.0.1", &resumed) == EBISU_SOCK_ERROR_NONE );
    }
    SECTION("a pin") {
        std::vector<unsigned char> pin = certificate_pin(server_certificate());
        options.ca_file = nullptr;
        options.verify = EBISU_TLS_VERIFY_PIN;
        options.pin = pin.data();
        CHECK( connect_with(options, server, "127.0.0.1", &resumed) == EBISU_SOCK_ERROR_NONE );
        pin[0] ^= 1;
        CHECK( connect_with(options, server, "127.0.0.1") == EBISU_SOCK_ERROR_VERIFY );
    }
    SECTION("none") {
        options.ca_file = nullptr;
        options.verify = EBISU_TLS_VERIFY_NONE;
        CHECK( connect_with(options, server, "127.0.0.1", &resumed) == EBISU_SOCK_ERROR_NONE );
    }

    SECTION("resuming sessions") {
        ebisu_openssl_tls_t tls;
        SECTION("for an hour by default") {
            REQUIRE( ebisu_openssl_tls_init_options(&tls, &options, nullptr) );
            CHECK( connect_with(options, server, "localhost", &resumed, &tls) ==
                    EBISU_SOCK_ERROR_NONE );
            CHECK_FALSE( resumed );
            CHECK( connect_with(options, server, "localhost", &resumed, &tls) ==
                    EBISU_SOCK_ERROR_NONE );
            CHECK( resumed );
        }
        SECTION("for an hour, on with 0") {
            options.resumption = EBISU_TLS_RESUMPTION_ON;
            REQUIRE( ebisu_openssl_tls_init_options(&tls, &options, nullptr) );
            connect_with(options, server, "localhost", &resumed, &tls);
            connect_with(options, server, "localhost", &resumed, &tls);
            CHECK( resumed );
        }
        SECTION("for the lifetime given") {
            options.resumption = EBISU_TLS_RESUMPTION_ON;
            options.session_lifetime = 1;
            REQUIRE( ebisu_openssl_tls_init_options(&tls, &options, nullptr) );
            connect_with(options, server, "localhost", &resumed, &tls);
            connect_with(options, server, "localhost", &resumed, &tls);
            CHECK( resumed );
            std::this_thread::sleep_for(std::chrono::milliseconds(1500));
            connect_with(options, server, "localhost", &resumed, &tls);
            CHECK_FALSE( resumed );
        }
        SECTION("not at all, off") {
            options.resumption = EBISU_TLS_RESUMPTION_OFF;
            options.session_lifetime = 3600;
            REQUIRE( ebisu_openssl_tls_init_options(&tls, &options, nullptr) );
            connect_with(options, server, "localhost", &resumed, &tls);
            connect_with(options, server, "localhost", &resumed, &tls);
            CHECK_FALSE( resumed );
        }
        ebisu_openssl_tls_free(&tls);
    }
}

namespace {

// What a setup callback was given, each time, and what it answers at each
// stage.
struct Setups {
    struct Call {
        ebisu_socket_stage_t stage;
        std::string host;
        uint16_t port;
        int fd;
        SSL* ssl;
        bool has_address;
    };
    std::vector<Call> calls;
    bool tcp_answer = true;
    bool tls_answer = true;

    // Records the call; at the TLS stage, has the connection take TLS 1.2
    // at the most, where OpenSSL can say so, which the connection shows.
    static bool setup(const ebisu_socket_setup_info_t* info, void* userdata) {
        Setups* setups = static_cast<Setups*>(userdata);
        Call call = { info->stage, info->host, info->port, -1, nullptr, info->address != nullptr };
        if (info->stage == EBISU_SOCKET_STAGE_TCP) {
            call.fd = *static_cast<const int*>(info->native);
        } else {
            call.ssl = static_cast<SSL*>(info->native);
#if (OPENSSL_VERSION_NUMBER >= 0x10100000L)
            SSL_set_max_proto_version(call.ssl, TLS1_2_VERSION);
#endif
        }
        setups->calls.push_back(call);
        return info->stage == EBISU_SOCKET_STAGE_TCP ? setups->tcp_answer : setups->tls_answer;
    }
};

bool other_setup(const ebisu_socket_setup_info_t*, void*)
{
    return true;
}

}

// Code that sets its sockets up from options names none of the port's
// setters: the options and the configuration make the socket the setters
// would.
TEST_CASE( "The OpenSSL socket takes its options whole" ) {
    test_callbacks::LoggerCtx logs;
    ebisu_tls_options_t tls_options;
    ebisu_tls_options_init(&tls_options);
    ebisu_server_clock_t server_clock;
    REQUIRE( ebisu_server_clock_init(&server_clock, ebisu_posix_system()) );
    ebisu_clock_t* clock = &server_clock.base;
    ebisu_openssl_tls_t tls;
    ebisu_socket_options_t options;
    ebisu_socket_options_init(&options);
    int userdata = 0;
    ebisu_openssl_socket_t sock;
    memset(&sock, 0xa5, sizeof(sock));
    ebisu_openssl_socket_t set;

    SECTION("none, as the port's init call and the configuration have them") {
        REQUIRE( ebisu_openssl_tls_init_options(&tls, &tls_options, nullptr) );
        REQUIRE( ebisu_openssl_socket_init_options(&sock, &tls, &options) );
        ebisu_openssl_socket_init(&set, 0, 0);
        ebisu_openssl_socket_set_tls(&set, &tls);
        CHECK( memcmp(&sock, &set, sizeof(sock)) == 0 );
    }
    SECTION("each, as its setter has it") {
        tls_options.clock = clock;
        tls_options.to_handshake = 9;
        REQUIRE( ebisu_openssl_tls_init_options(&tls, &tls_options, nullptr) );
        options.to_recv = 3;
        options.to_send = 4;
        options.to_connect = 7;
        options.keepalive_idle = 30;
        options.keepalive_interval = 5;
        options.keepalive_count = 6;
        options.nodelay = true;
        options.logger = logs.get();
        options.setup = other_setup;
        options.setup_userdata = &userdata;
        REQUIRE( ebisu_openssl_socket_init_options(&sock, &tls, &options) );
        ebisu_openssl_socket_init(&set, 3, 4);
        ebisu_openssl_socket_set_connect_timeout(&set, 7);
        ebisu_openssl_socket_set_keepalive(&set, 30, 5, 6);
        ebisu_openssl_socket_set_nodelay(&set, true);
        ebisu_openssl_socket_set_logger(&set, logs.get());
        ebisu_openssl_socket_set_setup(&set, other_setup, &userdata);
        ebisu_openssl_socket_set_tls(&set, &tls);
        ebisu_openssl_socket_set_clock(&set, clock);
        ebisu_openssl_socket_set_handshake_timeout(&set, 9);
        CHECK( memcmp(&sock, &set, sizeof(sock)) == 0 );
        CHECK( logs.lines.empty() );
    }
    SECTION("to_connect 0, as to_send's") {
        REQUIRE( ebisu_openssl_tls_init_options(&tls, &tls_options, nullptr) );
        options.to_send = 4;
        REQUIRE( ebisu_openssl_socket_init_options(&sock, &tls, &options) );
        ebisu_openssl_socket_init(&set, 0, 4);
        ebisu_openssl_socket_set_tls(&set, &tls);
        CHECK( memcmp(&sock, &set, sizeof(sock)) == 0 );
    }
    CHECK( ebisu_openssl_tls_ssl_ctx(&tls) == tls.ssl_ctx );
    ebisu_openssl_tls_free(&tls);
}

// For what the options don't have: the callback sets the TCP connection up
// before it connects, and the TLS connection before its handshake.
TEST_CASE( "The OpenSSL socket's setup sets each connection up, or refuses it" ) {
    LocalServer server;
    REQUIRE( server.listening );
    CaFile file;
    ebisu_openssl_tls_t tls;
    REQUIRE( ebisu_openssl_tls_init(&tls, file.path, nullptr, nullptr) );
    test_callbacks::LoggerCtx logs;
    Setups setups;
    ebisu_openssl_socket_t sock;
    ebisu_openssl_socket_init(&sock, 5, 5);
    ebisu_openssl_socket_set_tls(&sock, &tls);
    ebisu_openssl_socket_set_logger(&sock, logs.get());
    ebisu_openssl_socket_set_setup(&sock, Setups::setup, &setups);
    long detail = -1;

    SECTION("at each stage, with the socket and then the connection's SSL") {
        REQUIRE( connect_to(&sock, server) == EBISU_SOCK_OK );
        REQUIRE( setups.calls.size() >= 2 );
        const Setups::Call& tcp = setups.calls[setups.calls.size() - 2];
        const Setups::Call& tls_call = setups.calls.back();
        CHECK( tcp.stage == EBISU_SOCKET_STAGE_TCP );
        CHECK( tcp.host == "localhost" );
        CHECK( tcp.port == server.port );
        CHECK( tcp.fd == sock.socket );
        CHECK( tcp.has_address );
        CHECK( tls_call.stage == EBISU_SOCKET_STAGE_TLS );
        CHECK( tls_call.host == "localhost" );
        CHECK( tls_call.port == server.port );
        CHECK( tls_call.ssl == sock.ssl );
        CHECK_FALSE( tls_call.has_address );
#if (OPENSSL_VERSION_NUMBER >= 0x10100000L)
        // The server takes TLS 1.3, which the setup took away.
        CHECK( std::string(ebisu_openssl_socket_get_protocol(&sock)) == "TLSv1.2" );
#endif
        CHECK( logs.lines.empty() );
        CHECK( sock.base.ops->close(&sock.base) == EBISU_SOCK_OK );
    }
    SECTION("refused before connecting") {
        setups.tcp_answer = false;
        CHECK( connect_to(&sock, server) == EBISU_SOCK_FAIL );
        CHECK( setups.calls.size() == 1 );
        CHECK( last_error(&sock, &detail) == EBISU_SOCK_ERROR_SETUP );
        CHECK( detail == 0 );
#ifdef EBISU_NO_LOG
        CHECK( logs.lines.empty() );
#else
        CHECK( logged(logs, EBISU_LOG_ERROR, "the setup refused the connection to localhost") );
#endif
    }
    SECTION("refused before the handshake") {
        setups.tls_answer = false;
        CHECK( connect_to(&sock, server) == EBISU_SOCK_FAIL );
        REQUIRE( setups.calls.size() >= 2 );
        CHECK( setups.calls.back().stage == EBISU_SOCKET_STAGE_TLS );
        CHECK( last_error(&sock, &detail) == EBISU_SOCK_ERROR_SETUP );
        CHECK( detail == 0 );
        CHECK( sock.ssl == nullptr );
#ifdef EBISU_NO_LOG
        CHECK( logs.lines.empty() );
#else
        CHECK( logged(logs, EBISU_LOG_ERROR, "the setup refused the connection to localhost") );
#endif
        // And connects once it no longer refuses.
        setups.tls_answer = true;
        CHECK( connect_to(&sock, server) == EBISU_SOCK_OK );
        CHECK( sock.base.ops->close(&sock.base) == EBISU_SOCK_OK );
    }
    ebisu_openssl_tls_free(&tls);
}

TEST_CASE( "The OpenSSL socket gives up a handshake at its handshake timeout" ) {
    ebisu_openssl_socket_t sock;
    long detail = -1;
    RawServer server(say_nothing);
    ebisu_openssl_socket_init(&sock, 0, 0);

    SECTION("in place of the connect timeout") {
        ebisu_openssl_socket_set_connect_timeout(&sock, 30);
        ebisu_openssl_socket_set_handshake_timeout(&sock, 1);
    }
    SECTION("without a connect timeout") {
        ebisu_openssl_socket_set_connect_timeout(&sock, 0);
        ebisu_openssl_socket_set_handshake_timeout(&sock, 1);
    }
    auto start = std::chrono::steady_clock::now();
    CHECK( sock.base.ops->connect(&sock.base, "127.0.0.1", server.port) == EBISU_SOCK_FAIL );
    CHECK( seconds_since(start) >= 0.9 );
    CHECK( seconds_since(start) < 4 );
    CHECK( last_error(&sock, &detail) == EBISU_SOCK_ERROR_TIMEOUT );
}
