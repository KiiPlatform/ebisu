// What every socket does, as core's ebisu_socket.h has it, whichever it is: a
// socket of plain TCP, the POSIX port's or on Windows the Win32 port's, or one
// over TLS, the OpenSSL, mbedTLS or PolarSSL port's, these two over the POSIX
// port's socket; or the lwIP port's, on lwIP run in the program, as
// tests/lwip builds it. The suite is built once for each, as an executable of
// its own that tests the one EBISU_TEST_SOCKET_* names, against peers of the
// test's own on 127.0.0.1, the system's or lwIP's: over TLS, with OpenSSL, and
// certificates issued here, by a CA of the test's own.
//
// What a socket does of its own, such as its logger, its lookups and the TLS
// library's options, is in its own suite.

#include "catch_amalgamated.hpp"
#include "test_sockets.h"

#if defined(EBISU_TEST_SOCKET_OPENSSL) || defined(EBISU_TEST_SOCKET_MBEDTLS) || \
    defined(EBISU_TEST_SOCKET_POLARSSL)
#define EBISU_TEST_TLS 1
// OpenSSL's, for the TLS servers, first: PolarSSL's headers define macros,
// ASN1_BOOLEAN and the like, of the names of OpenSSL's types.
#include <openssl/ec.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/rand.h>
#include <openssl/ssl.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>
#endif

#include <ebisu_clock.h>
#include <ebisu_socket.h>
#ifdef _WIN32
#include <ebisu_win32.h>
#elif !defined(EBISU_TEST_SOCKET_LWIP) && !defined(EBISU_TEST_SOCKET_FREERTOS_TCP)
#include <ebisu_posix.h>
#endif

#if defined(EBISU_TEST_SOCKET_FREERTOS_TCP)
#include <ebisu_freertos_tcp.h>
#elif defined(EBISU_TEST_SOCKET_LWIP)
#include <ebisu_lwip.h>
#elif defined(EBISU_TEST_SOCKET_OPENSSL)
#include <ebisu_openssl.h>
#elif defined(EBISU_TEST_SOCKET_MBEDTLS)
#include <ebisu_mbedtls.h>
#include <mbedtls/ssl.h>
#elif defined(EBISU_TEST_SOCKET_POLARSSL)
#include <ebisu_polarssl.h>
#include <polarssl/ssl.h>
#endif

// POSIX's threads and signals, which the signals case and the servers' SIGPIPE
// take: not on Windows, nor FreeRTOS.
#if !defined(_WIN32) && !defined(EBISU_TEST_FREERTOS)
#define EBISU_TEST_POSIX_SIGNALS 1
#endif

#ifndef _WIN32
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/time.h>
#endif
#ifdef EBISU_TEST_POSIX_SIGNALS
#include <pthread.h>
#include <signal.h>
#include <thread>
#endif

#include <atomic>
#include <chrono>
#include <functional>
#include <string>
#include <vector>
#include <time.h>

#include "test_tasks.h"

using namespace test_sockets;

namespace {

// Lets one thread wait for another's word, 10 seconds at the most, so that a
// peer whose test failed before giving it still ends.
class Gate {
public:
    void open() { open_ = true; }
    bool wait() {
        const auto until = test_tasks::steady_clock::now() + std::chrono::seconds(10);
        while (!open_) {
            if (test_tasks::steady_clock::now() >= until) {
                return false;
            }
            test_tasks::sleep_ms(5);
        }
        return true;
    }

private:
    std::atomic<bool> open_{false};
};

// Bytes of a pattern, which a slip of one shows.
std::string pattern(size_t length, unsigned seed)
{
    std::string data(length, '\0');
    for (size_t i = 0; i < length; ++i) {
        data[i] = (char)((i * 7 + seed) % 251);
    }
    return data;
}

#ifdef EBISU_TEST_TLS
const time_t DAY = 24 * 60 * 60;

// EC P-256, quick to make, under valgrind too.
EVP_PKEY* make_key()
{
#if (OPENSSL_VERSION_NUMBER < 0x10100000L)
    // OpenSSL 1.0.2 writes the curve out in whole unless told to name it, and
    // then takes the certificate's key for another than the private one.
    EC_KEY* ec = EC_KEY_new_by_curve_name(NID_X9_62_prime256v1);
    REQUIRE( ec != nullptr );
    EC_KEY_set_asn1_flag(ec, OPENSSL_EC_NAMED_CURVE);
    REQUIRE( EC_KEY_generate_key(ec) == 1 );
    EVP_PKEY* key = EVP_PKEY_new();
    REQUIRE( EVP_PKEY_assign_EC_KEY(key, ec) == 1 );
    return key;
#else
    EVP_PKEY* key = nullptr;
    EVP_PKEY_CTX* ctx = EVP_PKEY_CTX_new_id(EVP_PKEY_EC, nullptr);
    REQUIRE( EVP_PKEY_keygen_init(ctx) == 1 );
    REQUIRE( EVP_PKEY_CTX_set_ec_paramgen_curve_nid(ctx, NID_X9_62_prime256v1) == 1 );
    REQUIRE( EVP_PKEY_keygen(ctx, &key) == 1 );
    EVP_PKEY_CTX_free(ctx);
    return key;
#endif
}

void add_extension(X509* cert, X509V3_CTX* ctx, int nid, const std::string& value)
{
    X509_EXTENSION* extension = X509V3_EXT_conf_nid(nullptr, ctx, nid,
            const_cast<char*>(value.c_str()));
    REQUIRE( extension != nullptr );
    REQUIRE( X509_add_ext(cert, extension, -1) == 1 );
    X509_EXTENSION_free(extension);
}

// A certificate for name, valid from not_before to not_after, issued by the
// issuer with its key, or self-signed without one: a CA's, or a server's,
// whose subjectAltName is DNS:name.
X509* issue(EVP_PKEY* key, const std::string& name, bool ca, time_t not_before,
        time_t not_after, X509* issuer = nullptr, EVP_PKEY* issuer_key = nullptr)
{
    static long serial = 1;
    X509* cert = X509_new();
    REQUIRE( X509_set_version(cert, 2) == 1 );
    ASN1_INTEGER_set(X509_get_serialNumber(cert), serial++);
    REQUIRE( ASN1_TIME_set(X509_get_notBefore(cert), not_before) != nullptr );
    REQUIRE( ASN1_TIME_set(X509_get_notAfter(cert), not_after) != nullptr );
    REQUIRE( X509_set_pubkey(cert, key) == 1 );
    // A name of its own, which X509_set_subject_name() copies: OpenSSL 4
    // gives the certificate's as const.
    X509_NAME* subject = X509_NAME_new();
    REQUIRE( X509_NAME_add_entry_by_txt(subject, "CN", MBSTRING_ASC,
            (const unsigned char*)name.c_str(), -1, -1, 0) == 1 );
    REQUIRE( X509_set_subject_name(cert, subject) == 1 );
    REQUIRE( X509_set_issuer_name(cert,
                issuer != nullptr ? X509_get_subject_name(issuer) : subject) == 1 );
    X509_NAME_free(subject);
    X509V3_CTX ctx;
    X509V3_set_ctx_nodb(&ctx);
    X509V3_set_ctx(&ctx, issuer != nullptr ? issuer : cert, cert, nullptr, nullptr, 0);
    if (ca) {
        add_extension(cert, &ctx, NID_basic_constraints, "critical,CA:TRUE");
        add_extension(cert, &ctx, NID_key_usage, "critical,keyCertSign,cRLSign");
    } else {
        add_extension(cert, &ctx, NID_basic_constraints, "CA:FALSE");
        add_extension(cert, &ctx, NID_subject_alt_name, "DNS:" + name);
        add_extension(cert, &ctx, NID_ext_key_usage, "serverAuth");
    }
    REQUIRE( X509_sign(cert, issuer_key != nullptr ? issuer_key : key, EVP_sha256()) > 0 );
    return cert;
}

std::string to_pem(X509* cert)
{
    BIO* bio = BIO_new(BIO_s_mem());
    REQUIRE( PEM_write_bio_X509(bio, cert) == 1 );
    char* data = nullptr;
    long length = BIO_get_mem_data(bio, &data);
    std::string pem(data, (size_t)length);
    BIO_free(bio);
    return pem;
}

// The test's CA, which the socket trusts, another it doesn't, each valid from
// a year ago for ten years, and a key for the servers' certificates.
struct Pki {
    time_t now;
    EVP_PKEY* ca_key;
    X509* ca;
    EVP_PKEY* other_key;
    X509* other;
    EVP_PKEY* key;

    Pki() : now(time(nullptr)) {
        ca_key = make_key();
        ca = issue(ca_key, "ebisu test CA", true, now - 365 * DAY, now + 3650 * DAY);
        other_key = make_key();
        other = issue(other_key, "another CA", true, now - 365 * DAY, now + 3650 * DAY);
        key = make_key();
    }

    // A server's certificate for name, valid from yesterday to tomorrow
    // unless otherwise, issued by the test's CA, unless by the other or
    // self-signed.
    enum By { CA, OTHER, SELF };
    X509* server(const std::string& name = "localhost", By by = CA, time_t not_before = 0,
            time_t not_after = 0) {
        if (not_before == 0) {
            not_before = now - DAY;
            not_after = now + DAY;
        }
        return by == SELF ? issue(key, name, false, not_before, not_after) :
            issue(key, name, false, not_before, not_after, by == CA ? ca : other,
                    by == CA ? ca_key : other_key);
    }
};

Pki& pki()
{
    static Pki instance;
    return instance;
}

// The certificate's SHA-256, as a pin.
std::string pin_of(X509* cert)
{
    unsigned char digest[EVP_MAX_MD_SIZE];
    unsigned int length = 0;
    REQUIRE( X509_digest(cert, EVP_sha256(), digest, &length) == 1 );
    REQUIRE( length == EBISU_TLS_PIN_SIZE );
    return std::string((const char*)digest, length);
}
#endif

// The test's end of a connection: TCP, or TLS over it.
class Peer {
public:
    Peer(socket_t fd, void* ssl) : fd_(fd), ssl_(ssl) {}
    ~Peer() {
        if (!closed_) {
            close();
        }
    }
    Peer(const Peer&) = delete;
    Peer& operator=(const Peer&) = delete;

    bool write(const std::string& data) {
#ifdef EBISU_TEST_TLS
        if (ssl_ != nullptr) {
            size_t at = 0;
            while (at < data.size()) {
                int n = SSL_write((SSL*)ssl_, data.data() + at, (int)(data.size() - at));
                if (n <= 0) {
                    return false;
                }
                at += (size_t)n;
            }
            return true;
        }
#endif
        return send_all(fd_, data.data(), data.size());
    }

    // Reads n bytes, within 10 seconds: false at the end, or on a failure.
    bool read(size_t n, std::string* out) {
        out->clear();
        while (out->size() < n) {
            char chunk[16384];
            int got = read_some(chunk, sizeof(chunk) < n - out->size() ? sizeof(chunk) :
                    n - out->size());
            if (got <= 0) {
                return false;
            }
            out->append(chunk, (size_t)got);
        }
        return true;
    }

    // Reads until the socket closes, or 10 seconds pass: what came.
    std::string read_to_end() {
        std::string all;
        char chunk[16384];
        int got;
        while ((got = read_some(chunk, sizeof(chunk))) > 0) {
            all.append(chunk, (size_t)got);
        }
        return all;
    }

    // Says over TLS that it is done, with a close_notify, and leaves the
    // connection open.
    void notify_close() {
#ifdef EBISU_TEST_TLS
        if (ssl_ != nullptr) {
            SSL_shutdown((SSL*)ssl_);
        }
#endif
    }

    // Ends the connection: over TLS, with a close_notify unless not to, then
    // TCP's FIN.
    void close(bool notify = true) {
        if (notify) {
            notify_close();
        }
        close_socket(fd_);
        closed_ = true;
    }

    // Ends the connection with a reset.
    void reset() {
        reset_socket(fd_);
        closed_ = true;
    }

private:
    int read_some(char* buffer, size_t length) {
        // Nothing of a connection closed here: its descriptor may be another
        // socket's by now, and lwIP 1.4's select fails an assertion on one
        // closed.
        if (closed_) {
            return -1;
        }
#ifdef EBISU_TEST_TLS
        if (ssl_ != nullptr) {
            // What a record already read has left, or the next: the socket's
            // readiness says nothing of the first. Its receive timeout bounds
            // the wait.
            return SSL_read((SSL*)ssl_, buffer, (int)length);
        }
#endif
        if (wait_readable(fd_, 10000) <= 0) {
            return -1;
        }
        return recv_some(fd_, buffer, length);
    }

    socket_t fd_;
    void* ssl_;
    bool closed_ = false;
};

// A server on 127.0.0.1 that serves each connection made to it in turn, on a
// thread of its own, with serve: over TLS, once the handshake is done, if the
// socket under test is TLS's, unless plain. It waits 10 seconds at the most
// for each connection.
class Server {
public:
    typedef std::function<void(Peer&)> serve_t;

    struct Options {
        Options() {}
        // Without TLS, whatever the socket under test is.
        bool plain = false;
        // The certificate it presents, which it takes, the test CA's for
        // localhost unless another.
        void* cert = nullptr;
        // The highest TLS version it takes, and the lowest, or 0 for
        // OpenSSL's.
        int max_version = 0;
        int min_version = 0;
        int connections = 1;
    };

    explicit Server(serve_t serve, Options options = Options()) {
#ifdef EBISU_TEST_TLS
        if (!options.plain) {
            // As OpenSSL 1.0.2, where the job of the oldest OpenSSL builds the
            // suite, has it too.
            SSL_library_init();
            ctx_ = SSL_CTX_new(SSLv23_server_method());
            X509* cert = options.cert != nullptr ? (X509*)options.cert : pki().server();
            REQUIRE( SSL_CTX_use_certificate(ctx_, cert) == 1 );
            X509_free(cert);
            REQUIRE( SSL_CTX_use_PrivateKey(ctx_, pki().key) == 1 );
#if (OPENSSL_VERSION_NUMBER < 0x10100000L)
            // ECDHE, which 1.0.2 has a server offer only when told to.
            REQUIRE( SSL_CTX_set_ecdh_auto(ctx_, 1) == 1 );
            if (options.min_version == TLS1_1_VERSION && options.max_version == TLS1_1_VERSION) {
                SSL_CTX_set_options(ctx_, SSL_OP_NO_SSLv3 | SSL_OP_NO_TLSv1 | SSL_OP_NO_TLSv1_2);
            }
#else
            if (options.min_version != 0) {
                REQUIRE( SSL_CTX_set_min_proto_version(ctx_, options.min_version) == 1 );
            }
            if (options.max_version != 0) {
                REQUIRE( SSL_CTX_set_max_proto_version(ctx_, options.max_version) == 1 );
            }
#endif
            if (options.max_version != 0 && options.max_version < TLS1_2_VERSION) {
#if (OPENSSL_VERSION_NUMBER < 0x10100000L)
                REQUIRE( SSL_CTX_set_cipher_list(ctx_, "AES128-SHA") == 1 );
#else
                // Security level 0, where TLS 1.0 and 1.1 still are.
                REQUIRE( SSL_CTX_set_cipher_list(ctx_, "AES128-SHA:@SECLEVEL=0") == 1 );
#endif
            }
        }
#endif
        listener_ = bound_socket(&port_);
        REQUIRE( listener_ != no_socket );
        thread_ = test_tasks::thread([this, serve, options] { run(serve, options.connections); });
    }

    ~Server() {
        stop_ = true;
        thread_.join();
        close_socket(listener_);
#ifdef EBISU_TEST_TLS
        SSL_CTX_free(ctx_);
#endif
    }

    Server(const Server&) = delete;
    Server& operator=(const Server&) = delete;

    uint16_t port() const { return port_; }
    int served() const { return served_; }

private:
    void run(serve_t serve, int connections) {
#ifdef EBISU_TEST_POSIX_SIGNALS
        // A write to a client that has gone fails here, rather than raise
        // SIGPIPE, which the socket under test is to keep from its own.
        sigset_t pipe;
        sigemptyset(&pipe);
        sigaddset(&pipe, SIGPIPE);
        pthread_sigmask(SIG_BLOCK, &pipe, nullptr);
#endif
        for (int i = 0; i < connections && !stop_; ) {
            if (wait_readable(listener_, 20) <= 0) {
                continue;
            }
            socket_t fd = accept_socket(listener_);
            ++i;
            if (fd == no_socket) {
                continue;
            }
            // A read that waits for a client that has gone ends.
            set_receive_timeout(fd, 10);
            void* ssl = nullptr;
#ifdef EBISU_TEST_TLS
            if (ctx_ != nullptr) {
                ssl = SSL_new(ctx_);
                SSL_set_fd((SSL*)ssl, (int)fd);
                if (SSL_accept((SSL*)ssl) != 1) {
                    SSL_free((SSL*)ssl);
                    close_socket(fd);
                    continue;
                }
            }
#endif
            {
                Peer peer(fd, ssl);
                ++served_;
                serve(peer);
            }
#ifdef EBISU_TEST_TLS
            if (ssl != nullptr) {
                SSL_free((SSL*)ssl);
            }
#endif
        }
    }

    socket_t listener_ = no_socket;
    uint16_t port_ = 0;
    std::atomic<bool> stop_{false};
    std::atomic<int> served_{0};
    test_tasks::thread thread_;
#ifdef EBISU_TEST_TLS
    SSL_CTX* ctx_ = nullptr;
#endif
};

// A clock that says the time it is set to.
struct FixedClock {
    ebisu_clock_t base;
    int64_t at;

    explicit FixedClock(int64_t seconds) : at(seconds) {
        static const ebisu_clock_ops_t ops = { now, nullptr, nullptr };
        base.ops = &ops;
    }
    static bool now(ebisu_clock_t* self, int64_t* out_now) {
        *out_now = ((FixedClock*)self)->at;
        return true;
    }
};

#if defined(EBISU_TEST_SOCKET_MBEDTLS) && !EBISU_MBEDTLS_SETS_RNG
// The application's random generator, which mbedTLS 2 without a CTR_DRBG of
// its own takes: OpenSSL's, which takes calls from more than one thread at
// once.
int application_rng(void*, unsigned char* output, size_t length)
{
    return RAND_bytes(output, (int)length) == 1 ? 0 : -1;
}
#endif

#if defined(EBISU_TEST_SOCKET_POLARSSL)
#if !EBISU_POLARSSL_SETS_RNG
int application_rng(void*, unsigned char* output, size_t length)
{
    return RAND_bytes(output, (int)length) == 1 ? 0 : -1;
}
#endif

// The application's random generator, where PolarSSL has none of its own, in
// each connection's setup.
void rng_setup(ssl_context* ssl, void*)
{
#if !EBISU_POLARSSL_SETS_RNG
    ssl_set_rng(ssl, application_rng, nullptr);
#else
    (void)ssl;
#endif
}
#endif

// The socket under test, as an application sets it up, with the receive and
// send timeouts given, and what the suite takes of it.
#if defined(EBISU_TEST_SOCKET_OPENSSL)
const char* const KIND = "the OpenSSL socket";

// The test CA's certificate in a file, as OpenSSL takes it.
const char* ca_file()
{
    static std::string path;
    if (path.empty()) {
        char name[] = "/tmp/ebisu_socket_contract_ca_XXXXXX";
        int fd = mkstemp(name);
        REQUIRE( fd >= 0 );
        std::string pem = to_pem(pki().ca);
        REQUIRE( ::write(fd, pem.data(), pem.size()) == (ssize_t)pem.size() );
        ::close(fd);
        path = name;
        atexit([] { unlink(path.c_str()); });
    }
    return path.c_str();
}

struct Client {
    ebisu_openssl_tls_t config;
    ebisu_openssl_socket_t tls;
    ebisu_socket_t* sock;
    unsigned int to_recv;
    unsigned int to_send;

    // The socket's receive and send timeouts bound each wait within the
    // handshake too, which under valgrind, on a slow machine, takes longer
    // than some cases' short ones: it connects with longer, and the case's
    // are the socket's once it has, as connected() sets them, which the
    // socket reads back for each send and receive.
    explicit Client(unsigned int to_recv = 5, unsigned int to_send = 5)
        : to_recv(to_recv), to_send(to_send) {
        REQUIRE( ebisu_openssl_tls_init(&config, ca_file(), nullptr, nullptr) );
        ebisu_openssl_socket_init(&tls, 30, 30);
        // Connecting, the handshake included, to a deadline of its own, rather
        // than the send timeout, which bounds it unless set and which some
        // cases keep short: under valgrind, on a slow machine, the handshake
        // takes longer.
        ebisu_openssl_socket_set_connect_timeout(&tls, 30);
        ebisu_openssl_socket_set_tls(&tls, &config);
        sock = &tls.base;
    }
    ~Client() {
        sock->ops->close(sock);
        ebisu_openssl_tls_free(&config);
    }
    bool set_verify(ebisu_tls_verify_t verify, const std::string& pin = "") {
        return ebisu_openssl_tls_set_verify(&config, verify,
                pin.empty() ? nullptr : (const unsigned char*)pin.data());
    }
    void set_clock(FixedClock* clock) {
        ebisu_openssl_socket_set_clock(&tls, &clock->base);
    }
    void connected() {
        for (int option : { SO_RCVTIMEO, SO_SNDTIMEO }) {
            timeval tv = { (time_t)(option == SO_RCVTIMEO ? to_recv : to_send), 0 };
            REQUIRE( setsockopt(tls.socket, SOL_SOCKET, option, &tv, sizeof(tv)) == 0 );
        }
    }
    void set_connect_timeout(unsigned int seconds) {
        ebisu_openssl_socket_set_connect_timeout(&tls, seconds);
    }
    // The port reads the connection's timeouts back from the system, which,
    // under qemu-user before 5.0, can't tell them.
    bool tells_timeouts() {
        struct timeval found;
        socklen_t length = sizeof(found);
        return getsockopt(tls.socket, SOL_SOCKET, SO_RCVTIMEO, &found, &length) == 0;
    }
    static const char* host() { return "localhost"; }
    static long refused() { return ECONNREFUSED; }
};
#elif defined(EBISU_TEST_SOCKET_MBEDTLS)
const char* const KIND = "the mbedTLS socket";

struct Client {
    ebisu_mbedtls_tls_t config;
    ebisu_posix_tcp_socket_t tcp;
    ebisu_mbedtls_socket_t tls;
    ebisu_socket_t* sock;

    explicit Client(unsigned int to_recv = 5, unsigned int to_send = 5) {
        std::string pem = to_pem(pki().ca);
        REQUIRE( ebisu_mbedtls_tls_init(&config, (const unsigned char*)pem.c_str(),
                    pem.size() + 1, nullptr) );
#if !EBISU_MBEDTLS_SETS_RNG
        mbedtls_ssl_conf_rng(ebisu_mbedtls_tls_config(&config), application_rng, nullptr);
#endif
        ebisu_posix_tcp_socket_init(&tcp, to_recv, to_send);
        ebisu_mbedtls_socket_init(&tls, &tcp.base, &config);
        // The handshake to a deadline of its own, rather than each of its
        // receives to the receive timeout, which some cases keep short.
        ebisu_mbedtls_socket_set_handshake_timeout(&tls, ebisu_posix_system(), 30);
        sock = &tls.base;
    }
    ~Client() {
        sock->ops->close(sock);
        ebisu_mbedtls_tls_free(&config);
    }
    bool set_verify(ebisu_tls_verify_t verify, const std::string& pin = "") {
        return ebisu_mbedtls_tls_set_verify(&config, verify,
                pin.empty() ? nullptr : (const unsigned char*)pin.data());
    }
    void set_clock(FixedClock* clock) {
        ebisu_mbedtls_socket_set_clock(&tls, &clock->base);
    }
    void connected() {}
    // The transport's, which connects.
    void set_connect_timeout(unsigned int seconds) {
        ebisu_posix_tcp_socket_set_connect_timeout(&tcp, seconds);
    }
    bool tells_timeouts() { return true; }
    static const char* host() { return "localhost"; }
    static long refused() { return ECONNREFUSED; }
};
#elif defined(EBISU_TEST_SOCKET_POLARSSL)
const char* const KIND = "the PolarSSL socket";

struct Client {
    ebisu_polarssl_tls_t config;
    ebisu_posix_tcp_socket_t tcp;
    ebisu_polarssl_socket_t tls;
    ebisu_socket_t* sock;

    explicit Client(unsigned int to_recv = 5, unsigned int to_send = 5) {
        std::string pem = to_pem(pki().ca);
        REQUIRE( ebisu_polarssl_tls_init(&config, (const unsigned char*)pem.c_str(),
                    pem.size() + 1, nullptr) );
        ebisu_polarssl_tls_set_setup(&config, rng_setup, nullptr);
        ebisu_posix_tcp_socket_init(&tcp, to_recv, to_send);
        ebisu_polarssl_socket_init(&tls, &tcp.base, &config);
        ebisu_polarssl_socket_set_handshake_timeout(&tls, ebisu_posix_system(), 30);
        sock = &tls.base;
    }
    ~Client() {
        sock->ops->close(sock);
        ebisu_polarssl_tls_free(&config);
    }
    bool set_verify(ebisu_tls_verify_t verify, const std::string& pin = "") {
        return ebisu_polarssl_tls_set_verify(&config, verify,
                pin.empty() ? nullptr : (const unsigned char*)pin.data());
    }
    void set_clock(FixedClock* clock) {
        ebisu_polarssl_socket_set_clock(&tls, &clock->base);
    }
    void connected() {}
    // The transport's, which connects.
    void set_connect_timeout(unsigned int seconds) {
        ebisu_posix_tcp_socket_set_connect_timeout(&tcp, seconds);
    }
    bool tells_timeouts() { return true; }
    static const char* host() { return "localhost"; }
    static long refused() { return ECONNREFUSED; }
};
#elif defined(EBISU_TEST_SOCKET_FREERTOS_TCP)
const char* const KIND = "the FreeRTOS-Plus-TCP socket";

struct Client {
    ebisu_freertos_tcp_socket_t tcp;
    ebisu_socket_t* sock;

    explicit Client(unsigned int to_recv = 5, unsigned int to_send = 5) {
        ebisu_freertos_tcp_socket_init(&tcp, to_recv, to_send);
        sock = &tcp.base;
    }
    ~Client() { sock->ops->close(sock); }
    void set_connect_timeout(unsigned int seconds) {
        ebisu_freertos_tcp_socket_set_connect_timeout(&tcp, seconds);
    }
    void connected() {}
    bool tells_timeouts() { return true; }
    static const char* host() { return "127.0.0.1"; }
    // FreeRTOS-Plus-TCP says a refusal as a connection that isn't, as
    // ebisu_freertos_tcp.h has it.
    static long refused() { return pdFREERTOS_ERRNO_ENOTCONN; }
};
#elif defined(EBISU_TEST_SOCKET_LWIP)
const char* const KIND = "the lwIP socket";

struct Client {
    ebisu_lwip_tcp_socket_t tcp;
    ebisu_socket_t* sock;

    explicit Client(unsigned int to_recv = 5, unsigned int to_send = 5) {
        ebisu_lwip_tcp_socket_init(&tcp, to_recv, to_send);
        sock = &tcp.base;
    }
    ~Client() { sock->ops->close(sock); }
    void set_connect_timeout(unsigned int seconds) {
        ebisu_lwip_tcp_socket_set_connect_timeout(&tcp, seconds);
    }
    void connected() {}
    bool tells_timeouts() { return true; }
    static const char* host() { return "127.0.0.1"; }
    // lwIP says a refusal as a reset of the connection it began.
    static long refused() { return ECONNRESET; }
};
#elif defined(_WIN32)
const char* const KIND = "the Win32 socket of plain TCP";

struct Client {
    ebisu_win32_tcp_socket_t tcp;
    ebisu_socket_t* sock;

    explicit Client(unsigned int to_recv = 5, unsigned int to_send = 5) {
        start_sockets();
        ebisu_win32_tcp_socket_init(&tcp, to_recv, to_send);
        // Windows tries a port of the loopback that refuses connections again
        // for some 2 seconds before it says so.
        ebisu_win32_tcp_socket_set_connect_timeout(&tcp, 10);
        sock = &tcp.base;
    }
    ~Client() { sock->ops->close(sock); }
    void connected() {}
    void set_connect_timeout(unsigned int seconds) {
        ebisu_win32_tcp_socket_set_connect_timeout(&tcp, seconds);
    }
    bool tells_timeouts() { return true; }
    static const char* host() { return "127.0.0.1"; }
    static long refused() { return WSAECONNREFUSED; }
};
#else
const char* const KIND = "the POSIX socket of plain TCP";

struct Client {
    ebisu_posix_tcp_socket_t tcp;
    ebisu_socket_t* sock;

    explicit Client(unsigned int to_recv = 5, unsigned int to_send = 5) {
        ebisu_posix_tcp_socket_init(&tcp, to_recv, to_send);
        sock = &tcp.base;
    }
    ~Client() { sock->ops->close(sock); }
    void connected() {}
    void set_connect_timeout(unsigned int seconds) {
        ebisu_posix_tcp_socket_set_connect_timeout(&tcp, seconds);
    }
    bool tells_timeouts() { return true; }
    static const char* host() { return "127.0.0.1"; }
    static long refused() { return ECONNREFUSED; }
};
#endif

// Connects as a case's client does: with its timeouts once connected.
ebisu_sock_code_t connect(Client& client, uint16_t port)
{
    ebisu_sock_code_t code = client.sock->ops->connect(client.sock, Client::host(), port);
    if (code == EBISU_SOCK_OK) {
        client.connected();
    }
    return code;
}

// Why the socket's last operation failed, and its detail.
ebisu_sock_error_t error_of(Client& client, long* out_detail = nullptr)
{
    long detail = 0;
    ebisu_sock_error_t error = client.sock->ops->last_error(client.sock, &detail);
    if (out_detail != nullptr) {
        *out_detail = detail;
    }
    return error;
}

// Sends data whole, as many calls as it takes: false if one fails.
bool send_whole(Client& client, const std::string& data)
{
    size_t at = 0;
    while (at < data.size()) {
        size_t sent = 0;
        if (client.sock->ops->send(client.sock, data.data() + at, data.size() - at, &sent) !=
                EBISU_SOCK_OK) {
            return false;
        }
        REQUIRE( sent > 0 );
        REQUIRE( sent <= data.size() - at );
        at += sent;
    }
    return true;
}

// Receives length bytes, as many calls as it takes, or what came before the
// end of the stream or a failure: what the last call returned in out_code.
std::string receive(Client& client, size_t length, ebisu_sock_code_t* out_code = nullptr)
{
    std::string data;
    ebisu_sock_code_t code = EBISU_SOCK_OK;
    std::vector<char> buffer(length);
    while (data.size() < length) {
        size_t received = 0;
        code = client.sock->ops->recv(client.sock, buffer.data(), length - data.size(),
                &received);
        if (code != EBISU_SOCK_OK || received == 0) {
            break;
        }
        REQUIRE( received <= length - data.size() );
        data.append(buffer.data(), received);
    }
    if (out_code != nullptr) {
        *out_code = code;
    }
    return data;
}

// One recv, its code and what it gave.
ebisu_sock_code_t recv_once(Client& client, size_t length, std::string* out)
{
    std::vector<char> buffer(length);
    size_t received = 0;
    ebisu_sock_code_t code = client.sock->ops->recv(client.sock, buffer.data(), length,
            &received);
    out->assign(buffer.data(), received);
    return code;
}

typedef test_tasks::steady_clock steady;

long long ms_since(steady::time_point start)
{
    return (long long)std::chrono::duration_cast<std::chrono::milliseconds>(
            steady::now() - start).count();
}

} // namespace

TEST_CASE( "A socket connects, and sends and receives what its peer does" ) {
    INFO( KIND );
    const std::string up = pattern(256 * 1024, 1);
    const std::string down = pattern(256 * 1024, 2);
    std::atomic<bool> got_up{false};
    Gate read_up;
    Server server([&](Peer& peer) {
        std::string ping;
        std::string got;
        if (peer.read(4, &ping) && ping == "ping" && peer.write("pong") &&
                peer.read(up.size(), &got)) {
            got_up = got == up;
            read_up.open();
            peer.write(down);
        }
        peer.read_to_end();
    });
    Client client;
    REQUIRE( connect(client, server.port()) == EBISU_SOCK_OK );
    REQUIRE( send_whole(client, "ping") );
    CHECK( receive(client, 4) == "pong" );
    REQUIRE( send_whole(client, up) );
    CHECK( receive(client, down.size()) == down );
    REQUIRE( read_up.wait() );
    CHECK( got_up );
}

TEST_CASE( "A socket connects again once closed" ) {
    INFO( KIND );
    Server::Options options;
    options.connections = 2;
    Server server([](Peer& peer) {
        std::string word;
        if (peer.read(3, &word)) {
            peer.write(word);
        }
        peer.read_to_end();
    }, options);
    Client client;
    for (const char* word : { "one", "two" }) {
        CAPTURE( word );
        REQUIRE( connect(client, server.port()) == EBISU_SOCK_OK );
        REQUIRE( send_whole(client, word) );
        CHECK( receive(client, 3) == word );
        CHECK( client.sock->ops->close(client.sock) == EBISU_SOCK_OK );
    }
}

TEST_CASE( "A socket's receive that times out says so, and the connection goes on" ) {
    INFO( KIND );
    Gate late;
    Server server([&](Peer& peer) {
        if (late.wait()) {
            peer.write("late");
        }
        peer.read_to_end();
    });
    // 2 seconds, which an OpenSSL handshake under valgrind takes within each
    // of its waits.
    Client client(2);
    REQUIRE( connect(client, server.port()) == EBISU_SOCK_OK );
    std::string got;
    auto start = steady::now();
    CHECK( recv_once(client, 16, &got) == EBISU_SOCK_FAIL );
    const long long ms = ms_since(start);
    CHECK( ms >= 1900 );
    CHECK( ms < 6000 );
    CHECK( got.empty() );
    REQUIRE( client.sock->ops->recv_timed_out != nullptr );
    CHECK( client.sock->ops->recv_timed_out(client.sock) );
    CHECK( error_of(client) == EBISU_SOCK_ERROR_TIMEOUT );
    late.open();
    CHECK( receive(client, 4) == "late" );
}

TEST_CASE( "A socket takes its peer's close for the end of the stream" ) {
    INFO( KIND );
    bool notify = true;
    bool left_open = false;
#ifdef EBISU_TEST_TLS
    SECTION("with a close_notify") {
    }
    // A peer that says it is done and leaves the connection open, as TLS lets
    // it, for the socket to close: the end of the stream all the same, with no
    // FIN to come.
    SECTION("with a close_notify, the connection left open") {
        left_open = true;
    }
    // A peer that closes the connection without one, as many servers do.
    SECTION("without a close_notify") {
        notify = false;
    }
#endif
    Gate done;
    Server server([&](Peer& peer) {
        peer.write("bye");
        if (left_open) {
            peer.notify_close();
            done.wait();
            peer.close(false);
        } else {
            peer.close(notify);
        }
    });
    Client client;
    REQUIRE( connect(client, server.port()) == EBISU_SOCK_OK );
    CHECK( receive(client, 3) == "bye" );
    std::string got;
    CHECK( recv_once(client, 16, &got) == EBISU_SOCK_OK );
    CHECK( got.empty() );
    // And it stays the end, which recv_wait has at once.
    CHECK( recv_once(client, 16, &got) == EBISU_SOCK_OK );
    CHECK( got.empty() );
    if (client.sock->ops->recv_wait != nullptr) {
        CHECK( client.sock->ops->recv_wait(client.sock, 0) );
    }
    done.open();
}

TEST_CASE( "A socket says its peer reset the connection" ) {
    INFO( KIND );
    Server server([](Peer& peer) {
        std::string word;
        peer.read(4, &word);
        peer.reset();
    });
    Client client;
    REQUIRE( connect(client, server.port()) == EBISU_SOCK_OK );
    REQUIRE( send_whole(client, "gone") );
    std::string got;
    CHECK( recv_once(client, 16, &got) == EBISU_SOCK_FAIL );
    CHECK( got.empty() );
    if (client.sock->ops->recv_timed_out != nullptr) {
        CHECK( !client.sock->ops->recv_timed_out(client.sock) );
    }
    CHECK( error_of(client) == EBISU_SOCK_ERROR_CLOSED );
}

TEST_CASE( "A socket's send to a peer that has gone fails" ) {
    INFO( KIND );
    Gate connected;
    Gate gone;
    Server server([&](Peer& peer) {
        // Once the client's connect has returned: a reset between its wait
        // and its look at the socket's error would fail the connect instead.
        if (connected.wait()) {
            peer.reset();
        }
        gone.open();
    });
    Client client;
    REQUIRE( connect(client, server.port()) == EBISU_SOCK_OK );
    connected.open();
    REQUIRE( gone.wait() );
    // What the system still takes goes nowhere: a send fails soon after.
    const std::string chunk(16 * 1024, 'x');
    bool failed = false;
    for (int i = 0; i < 100 && !failed; ++i) {
        size_t sent = 0;
        failed = client.sock->ops->send(client.sock, chunk.data(), chunk.size(), &sent) ==
            EBISU_SOCK_FAIL;
        test_tasks::sleep_ms(10);
    }
    REQUIRE( failed );
    CHECK( error_of(client) == EBISU_SOCK_ERROR_CLOSED );
    // And so does each send after it.
    size_t sent = 0;
    CHECK( client.sock->ops->send(client.sock, chunk.data(), chunk.size(), &sent) ==
            EBISU_SOCK_FAIL );
    CHECK( error_of(client) == EBISU_SOCK_ERROR_CLOSED );
}

TEST_CASE( "A socket's send that times out says so" ) {
    INFO( KIND );
    // A peer that reads nothing until the test is done, so that what is sent
    // fills the system's buffers, and a send waits.
    Gate done;
    Server server([&](Peer& peer) {
        done.wait();
        peer.reset();
    });
    Client client(5, 1);
    REQUIRE( connect(client, server.port()) == EBISU_SOCK_OK );
    const std::string chunk(64 * 1024, 'x');
    bool failed = false;
    auto start = steady::now();
    // 256 MB at the most, far more than the buffers of the loopback.
    for (int i = 0; i < 4096 && !failed; ++i) {
        size_t sent = 0;
        failed = client.sock->ops->send(client.sock, chunk.data(), chunk.size(), &sent) ==
            EBISU_SOCK_FAIL;
    }
    done.open();
    REQUIRE( failed );
    CHECK( error_of(client) == EBISU_SOCK_ERROR_TIMEOUT );
    CHECK( ms_since(start) >= 900 );
}

TEST_CASE( "A socket's recv_wait waits for something for recv to return" ) {
    INFO( KIND );
    Gate go;
    std::function<void(Peer&)> then = [](Peer&) {};
    std::string expected;
    bool end = false;
    SECTION("data") {
        then = [](Peer& peer) { peer.write("data"); };
        expected = "data";
    }
    SECTION("the end of the stream") {
        then = [](Peer& peer) { peer.close(); };
        end = true;
    }
    Server server([&](Peer& peer) {
        if (go.wait()) {
            then(peer);
        }
        peer.read_to_end();
    });
    Client client;
    REQUIRE( connect(client, server.port()) == EBISU_SOCK_OK );
    REQUIRE( client.sock->ops->recv_wait != nullptr );
    // Nothing yet: it waits as long as it is told, and not at all for 0.
    auto start = steady::now();
    CHECK( !client.sock->ops->recv_wait(client.sock, 300) );
    CHECK( ms_since(start) >= 280 );
    CHECK( ms_since(start) < 3000 );
    start = steady::now();
    CHECK( !client.sock->ops->recv_wait(client.sock, 0) );
    CHECK( ms_since(start) < 200 );
    go.open();
    start = steady::now();
    CHECK( client.sock->ops->recv_wait(client.sock, 5000) );
    CHECK( ms_since(start) < 4000 );
    // And recv returns it as it would have without the wait.
    std::string got;
    CHECK( recv_once(client, 16, &got) == EBISU_SOCK_OK );
    if (end) {
        CHECK( got.empty() );
    } else {
        CHECK( got == expected );
    }
}

TEST_CASE( "A socket says why it failed to connect" ) {
    INFO( KIND );
    Client client;
    long detail = 0;
    SECTION("a port that refuses the connection") {
        uint16_t port = 0;
        socket_t refusing = bound_socket(&port, false, false);
        REQUIRE( refusing != no_socket );
        CHECK( connect(client, port) == EBISU_SOCK_FAIL );
        close_socket(refusing);
        CHECK( error_of(client, &detail) == EBISU_SOCK_ERROR_CONNECT );
        CHECK( detail == Client::refused() );
    }
    SECTION("a host that doesn't resolve") {
        unknown_names names;
        CHECK( client.sock->ops->connect(client.sock, "nowhere.invalid", 80) ==
                EBISU_SOCK_FAIL );
        CHECK( error_of(client, &detail) == EBISU_SOCK_ERROR_DNS );
        // The resolver's.
        CHECK( detail != 0 );
    }
    // A socket that failed is closed as one that didn't.
    CHECK( client.sock->ops->close(client.sock) == EBISU_SOCK_OK );
}

TEST_CASE( "A socket closes without a connection" ) {
    INFO( KIND );
    Client client;
    CHECK( client.sock->ops->close(client.sock) == EBISU_SOCK_OK );
    CHECK( client.sock->ops->close(client.sock) == EBISU_SOCK_OK );
}

// Where nothing answers, connect() waited for TCP to give up, about two
// minutes on Linux.
TEST_CASE( "A socket gives up connecting at its connect timeout" ) {
    INFO( KIND );
    unanswered_port unanswered;
    REQUIRE( unanswered.ready() );
    Client client;
    client.set_connect_timeout(1);
    auto start = steady::now();
    // The port's address alone, which a name could add others to.
    CHECK( client.sock->ops->connect(client.sock, unanswered.host, unanswered.port) ==
            EBISU_SOCK_FAIL );
    const long long ms = ms_since(start);
    CHECK( ms >= 900 );
    CHECK( ms < 5000 );
    CHECK( error_of(client) == EBISU_SOCK_ERROR_TIMEOUT );
}

TEST_CASE( "A socket's recv after recv_wait says the peer reset the connection" ) {
    INFO( KIND );
    Gate go;
    Server server([&](Peer& peer) {
        if (go.wait()) {
            peer.reset();
        }
    });
    Client client;
    REQUIRE( connect(client, server.port()) == EBISU_SOCK_OK );
    REQUIRE( client.sock->ops->recv_wait != nullptr );
    go.open();
    CHECK( client.sock->ops->recv_wait(client.sock, 5000) );
    std::string got;
    CHECK( recv_once(client, 16, &got) == EBISU_SOCK_FAIL );
    CHECK( got.empty() );
    CHECK( error_of(client) == EBISU_SOCK_ERROR_CLOSED );
}

// Over TLS, what a record held and recv didn't return is the TLS library's,
// with nothing left for the system's socket to say.
TEST_CASE( "A socket's recv_wait returns at once for what recv left" ) {
    INFO( KIND );
    Server server([](Peer& peer) {
        peer.write("abcdef");
        peer.read_to_end();
    });
    Client client;
    REQUIRE( connect(client, server.port()) == EBISU_SOCK_OK );
    REQUIRE( receive(client, 2) == "ab" );
    auto start = steady::now();
    CHECK( client.sock->ops->recv_wait(client.sock, 5000) );
    CHECK( ms_since(start) < 1000 );
    CHECK( receive(client, 4) == "cdef" );
}

#ifdef EBISU_TEST_POSIX_SIGNALS
namespace {

void on_test_signal(int) {}

// Signals the thread that makes it every period_ms, with a handler that has
// SA_RESTART, as a timer, or SIGCHLD from children, would: until it goes, or
// for 10 seconds, so that a timeout signals keep from running out fails the
// test rather than hang it.
struct Signaller {
    pthread_t target;
    std::atomic<bool> stop;
    std::thread thread;
    struct sigaction before;

    explicit Signaller(int period_ms) : target(pthread_self()), stop(false) {
        struct sigaction sa;
        memset(&sa, 0, sizeof(sa));
        sa.sa_handler = on_test_signal;
        sa.sa_flags = SA_RESTART;
        sigaction(SIGUSR1, &sa, &before);
        thread = std::thread([this, period_ms]() {
            for (int t = 0; t < 10000 && !stop; t += period_ms) {
                std::this_thread::sleep_for(std::chrono::milliseconds(period_ms));
                if (!stop) {
                    pthread_kill(target, SIGUSR1);
                }
            }
        });
    }
    ~Signaller() {
        stop = true;
        thread.join();
        sigaction(SIGUSR1, &before, nullptr);
    }
};

}

// A socket with a timeout set fails with EINTR on a signal, SA_RESTART or not,
// and one called again starts its timeout over: signals more often than it
// kept it from ever running out. A TLS library takes EINTR for a read or a
// write to try again, which took the first signal for the timeout.
TEST_CASE( "A socket's timeouts run out though signals come meanwhile" ) {
    INFO( KIND );
    Gate late;
    Gate done;
    Server server([&](Peer& peer) {
        if (late.wait()) {
            peer.write("late");
        }
        done.wait();
        peer.reset();
    });
    // 2 seconds, which an OpenSSL handshake under valgrind takes within each
    // of its waits.
    Client client(2, 2);
    REQUIRE( connect(client, server.port()) == EBISU_SOCK_OK );
    if (!client.tells_timeouts()) {
        late.open();
        done.open();
        SKIP( "the system can't tell a socket's timeouts" );
    }

    SECTION("receiving") {
        std::string got;
        ebisu_sock_code_t code = EBISU_SOCK_OK;
        long long ms = 0;
        {
            Signaller signaller(200);
            auto start = steady::now();
            code = recv_once(client, 16, &got);
            ms = ms_since(start);
        }
        CHECK( code == EBISU_SOCK_FAIL );
        CHECK( error_of(client) == EBISU_SOCK_ERROR_TIMEOUT );
        CHECK( ms >= 1900 );
        CHECK( ms < 5000 );
    }

    SECTION("receiving what comes in time") {
        std::string got;
        {
            Signaller signaller(100);
            test_tasks::thread opener([&late]() {
                test_tasks::sleep_ms(450);
                late.open();
            });
            got = receive(client, 4);
            opener.join();
        }
        CHECK( got == "late" );
    }

    SECTION("sending, with the peer reading nothing") {
        const std::string chunk(64 * 1024, 'x');
        ebisu_sock_code_t code = EBISU_SOCK_OK;
        long long ms = 0;
        {
            Signaller signaller(200);
            // Each send that doesn't fail sends something, until the buffers
            // are full: the one that then fails is the one timed.
            for (int i = 0; i < 4096 && code == EBISU_SOCK_OK; ++i) {
                size_t sent = 0;
                auto start = steady::now();
                code = client.sock->ops->send(client.sock, chunk.data(), chunk.size(), &sent);
                ms = ms_since(start);
            }
        }
        CHECK( code == EBISU_SOCK_FAIL );
        CHECK( error_of(client) == EBISU_SOCK_ERROR_TIMEOUT );
        CHECK( ms >= 1900 );
        CHECK( ms < 5000 );
    }

    SECTION("waiting with recv_wait, for the whole of its timeout") {
        bool ready = true;
        long long ms = 0;
        {
            Signaller signaller(200);
            auto start = steady::now();
            ready = client.sock->ops->recv_wait(client.sock, 2000);
            ms = ms_since(start);
        }
        CHECK_FALSE( ready );
        CHECK( ms >= 1950 );
        CHECK( ms < 5000 );
    }
    // The peer, which waits for neither once the case is done.
    late.open();
    done.open();
}
#endif

#ifdef EBISU_TEST_TLS
TEST_CASE( "A TLS socket refuses a certificate its CA didn't issue, or for another host" ) {
    INFO( KIND );
    Server::Options options;
    SECTION("another CA's") {
        options.cert = pki().server("localhost", Pki::OTHER);
    }
    SECTION("for another host") {
        options.cert = pki().server("server.example.com");
    }
    SECTION("self-signed") {
        options.cert = pki().server("localhost", Pki::SELF);
    }
    SECTION("expired") {
        options.cert = pki().server("localhost", Pki::CA, pki().now - 3 * DAY,
                pki().now - 2 * DAY);
    }
    SECTION("not yet valid") {
        options.cert = pki().server("localhost", Pki::CA, pki().now + 2 * DAY,
                pki().now + 3 * DAY);
    }
    Server server([](Peer&) {}, options);
    Client client;
    CHECK( connect(client, server.port()) == EBISU_SOCK_FAIL );
    CHECK( error_of(client) == EBISU_SOCK_ERROR_VERIFY );
}

// What the socket can't take is refused, and it checks as it did.
TEST_CASE( "A TLS socket refuses a verify mode it can't take" ) {
    INFO( KIND );
    Server::Options options;
    options.cert = pki().server("server.example.com");
    Server server([](Peer&) {}, options);
    Client client;
    // A pin without one, and a mode that isn't one.
    CHECK( !client.set_verify(EBISU_TLS_VERIFY_PIN) );
    CHECK( !client.set_verify((ebisu_tls_verify_t)42) );
    CHECK( connect(client, server.port()) == EBISU_SOCK_FAIL );
    CHECK( error_of(client) == EBISU_SOCK_ERROR_VERIFY );
}

TEST_CASE( "A TLS socket checks the certificate as it is set to" ) {
    INFO( KIND );
    Server::Options options;
    Client client;
    ebisu_sock_code_t expected = EBISU_SOCK_OK;
    SECTION("its chain alone, for another host") {
        options.cert = pki().server("server.example.com");
        REQUIRE( client.set_verify(EBISU_TLS_VERIFY_CHAIN) );
    }
    SECTION("its chain alone, from another CA") {
        options.cert = pki().server("localhost", Pki::OTHER);
        REQUIRE( client.set_verify(EBISU_TLS_VERIFY_CHAIN) );
        expected = EBISU_SOCK_FAIL;
    }
    SECTION("a pin of it") {
        X509* cert = pki().server("server.example.com", Pki::SELF);
        REQUIRE( client.set_verify(EBISU_TLS_VERIFY_PIN, pin_of(cert)) );
        options.cert = cert;
    }
    SECTION("a pin of another") {
        X509* other = pki().server("localhost", Pki::SELF);
        REQUIRE( client.set_verify(EBISU_TLS_VERIFY_PIN, pin_of(other)) );
        X509_free(other);
        options.cert = pki().server("localhost");
        expected = EBISU_SOCK_FAIL;
    }
    SECTION("nothing") {
        options.cert = pki().server("server.example.com", Pki::OTHER);
        REQUIRE( client.set_verify(EBISU_TLS_VERIFY_NONE) );
    }
    Server server([](Peer& peer) { peer.write("ok"); peer.read_to_end(); }, options);
    CHECK( connect(client, server.port()) == expected );
    if (expected == EBISU_SOCK_OK) {
        CHECK( receive(client, 2) == "ok" );
    } else {
        CHECK( error_of(client) == EBISU_SOCK_ERROR_VERIFY );
    }
}

TEST_CASE( "A TLS socket checks the certificate's dates at its clock's time" ) {
    INFO( KIND );
    // Valid a week from now, for two days: not now, but at the clock's time.
    Server::Options options;
    options.cert = pki().server("localhost", Pki::CA, pki().now + 7 * DAY, pki().now + 9 * DAY);
    Server server([](Peer& peer) { peer.write("ok"); peer.read_to_end(); }, options);
    Client client;
    FixedClock clock(pki().now + 8 * DAY);
    client.set_clock(&clock);
    REQUIRE( connect(client, server.port()) == EBISU_SOCK_OK );
    CHECK( receive(client, 2) == "ok" );
}

TEST_CASE( "A TLS socket fails a handshake with a server that doesn't speak TLS" ) {
    INFO( KIND );
    Server::Options options;
    options.plain = true;
    Server server([](Peer& peer) {
        peer.write("HTTP/1.1 400 Bad Request\r\nContent-Length: 0\r\n\r\n");
        peer.read_to_end();
    }, options);
    Client client;
    CHECK( connect(client, server.port()) == EBISU_SOCK_FAIL );
    CHECK( error_of(client) == EBISU_SOCK_ERROR_TLS );
}

TEST_CASE( "A TLS socket says when the server has no TLS version in common with it" ) {
    INFO( KIND );
    Server::Options options;
    options.min_version = TLS1_1_VERSION;
    options.max_version = TLS1_1_VERSION;
    Server server([](Peer&) {}, options);
    Client client;
    CHECK( connect(client, server.port()) == EBISU_SOCK_FAIL );
    CHECK( error_of(client) == EBISU_SOCK_ERROR_TLS_MISMATCH );
}

// A TLS 1.3 server sends session tickets right after the handshake: records
// without data, which recv_wait reads and goes on waiting.
TEST_CASE( "A TLS socket's recv_wait doesn't take a TLS 1.3 server's tickets for data" ) {
    INFO( KIND );
    Gate go;
    Server server([&](Peer& peer) {
        if (go.wait()) {
            peer.write("data");
        }
        peer.read_to_end();
    });
    Client client;
    REQUIRE( connect(client, server.port()) == EBISU_SOCK_OK );
    auto start = steady::now();
    CHECK( !client.sock->ops->recv_wait(client.sock, 300) );
    CHECK( ms_since(start) >= 280 );
    CHECK( ms_since(start) < 3000 );
    CHECK( !client.sock->ops->recv_wait(client.sock, 0) );
    go.open();
    CHECK( client.sock->ops->recv_wait(client.sock, 5000) );
    CHECK( receive(client, 4) == "data" );
}
#endif
