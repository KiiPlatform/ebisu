// The tests of the platform's TLS ports over another socket, its mbedTLS port
// and its PolarSSL port, experimental, each over the POSIX port's socket of
// plain TCP, against TLS servers of the test's own on the loopback, made with
// OpenSSL, and certificates issued by a CA of the test's own, as
// tls_test_server.h describes them. CMakeLists.txt builds the suite for each,
// with EBISU_TEST_TLS_MBEDTLS or EBISU_TEST_TLS_POLARSSL; and
// tests/esp32/mbedtls for the mbedTLS port on ESP-IDF, over the lwIP port's
// socket, on the FreeRTOS port's system, against the servers
// tls_test_helper.cpp makes on the host, as tls_test_remote.cpp asks for them.
// They take the same tests, but for what is TLS 1.3's, which PolarSSL hasn't;
// and PolarSSL, which has no configuration to keep the application's settings
// in, has them in a setup of the application's that it calls for each
// connection.
#include "catch_amalgamated.hpp"

#include "tls_test_server.h"

#include <ebisu_server_clock.h>
#if defined(ESP_PLATFORM)
#include <ebisu_freertos.h>
#include <ebisu_lwip.h>
#else
#include <ebisu_posix.h>
#endif

// The port the suite is built for: its functions, PORT(socket_init) for
// ebisu_mbedtls_socket_init(); the library's, LIB(ssl_read) for
// mbedtls_ssl_read();
// the library's error codes, TEST_ERR(SSL_NO_RNG), certificate flags,
// TEST_BADCERT(EXPIRED), and cipher suites, TEST_SUITE(...); and what differs.
#if defined(EBISU_TEST_TLS_MBEDTLS)
#include <ebisu_mbedtls.h>

#include <mbedtls/ssl.h>
#include <mbedtls/x509.h>
#if !defined(MBEDTLS_VERSION_NUMBER)
#include <mbedtls/version.h>
#endif

#define KIND "mbedTLS"
#define PORT(name) ebisu_mbedtls_##name
#if defined(MBEDTLS_FS_IO)
#define TEST_FS_IO 1
#endif
#define LIB(name) mbedtls_##name
#define TEST_ERR(name) MBEDTLS_ERR_##name
#define TEST_BADCERT(name) MBEDTLS_X509_BADCERT_##name
#define TEST_SUITE(name) MBEDTLS_TLS_##name
#define PORT_SETS_RNG EBISU_MBEDTLS_SETS_RNG
#if defined(MBEDTLS_HAVE_TIME_DATE)
#define TEST_HAVE_TIME 1
#endif
#if defined(MBEDTLS_SSL_PROTO_TLS1_3)
#define TEST_TLS13 1
#endif
// What a server that answers in TLS 1.0 fails the handshake with: mbedTLS 2's
// name for it before 2.28.
#if MBEDTLS_VERSION_MAJOR < 3 && !defined(MBEDTLS_ERR_SSL_BAD_PROTOCOL_VERSION)
#define TEST_ERR_OLD_VERSION MBEDTLS_ERR_SSL_BAD_HS_PROTOCOL_VERSION
#else
#define TEST_ERR_OLD_VERSION MBEDTLS_ERR_SSL_BAD_PROTOCOL_VERSION
#endif
// What the port takes in a record, as it works it out.
#if defined(MBEDTLS_SSL_IN_CONTENT_LEN)
#define IN_CONTENT_LEN MBEDTLS_SSL_IN_CONTENT_LEN
#define IN_CONTENT_LEN_OPTION "MBEDTLS_SSL_IN_CONTENT_LEN"
#else
#define IN_CONTENT_LEN MBEDTLS_SSL_MAX_CONTENT_LEN
#define IN_CONTENT_LEN_OPTION "MBEDTLS_SSL_MAX_CONTENT_LEN"
#endif
#elif defined(EBISU_TEST_TLS_POLARSSL)
#include <ebisu_polarssl.h>

#include <polarssl/ssl.h>
#include <polarssl/version.h>
#include <polarssl/x509.h>

#define KIND "PolarSSL"
#define PORT(name) ebisu_polarssl_##name
#if defined(POLARSSL_FS_IO)
#define TEST_FS_IO 1
#endif
#define LIB(name) name
#define TEST_ERR(name) POLARSSL_ERR_##name
#define TEST_BADCERT(name) BADCERT_##name
#define TEST_SUITE(name) TLS_##name
#define PORT_SETS_RNG EBISU_POLARSSL_SETS_RNG
#if defined(POLARSSL_HAVE_TIME)
#define TEST_HAVE_TIME 1
#endif
#define TEST_ERR_OLD_VERSION POLARSSL_ERR_SSL_BAD_HS_PROTOCOL_VERSION
#define IN_CONTENT_LEN SSL_MAX_CONTENT_LEN
#define IN_CONTENT_LEN_OPTION "SSL_MAX_CONTENT_LEN"
#else
#error "Built for no port: EBISU_TEST_TLS_MBEDTLS or EBISU_TEST_TLS_POLARSSL"
#endif

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <vector>

namespace {

using namespace tls_test;

// The TCP socket the port's sockets are over, and the system they are given:
// the POSIX port's, or, on ESP-IDF, the lwIP port's and the FreeRTOS port's,
// as an application there has them.
#if defined(ESP_PLATFORM)
typedef ebisu_lwip_tcp_socket_t TcpSocket;

void tcp_socket_make(TcpSocket* tcp, unsigned int to_recv, unsigned int to_send)
{
    ebisu_lwip_tcp_socket_init(tcp, to_recv, to_send);
}

bool tcp_socket_make_options(TcpSocket* tcp, const ebisu_socket_options_t* options)
{
    return ebisu_lwip_tcp_socket_init_options(tcp, options);
}

bool tcp_open(const TcpSocket* tcp)
{
    return tcp->_socket >= 0;
}

// The time of day, as the POSIX port's system clock gives it.
bool time_of_day(ebisu_clock_t*, int64_t* out_now)
{
    return ebisu_clock_from_system_time((int64_t)time(nullptr), out_now);
}

// The system, whose tasks have the stack a TLS connection takes, at the
// tests' priority, with the time of day for its clock.
ebisu_system_t* test_system()
{
    static const ebisu_clock_ops_t clock_ops = { time_of_day, nullptr, nullptr };
    static ebisu_clock_t clock = { &clock_ops };
    static ebisu_freertos_system_t system;
    static const bool made = [] {
        ebisu_freertos_system_init(&system, 16384, 1);
        ebisu_freertos_system_set_clock(&system, &clock);
        return true;
    }();
    (void)made;
    return &system.base;
}
#else
typedef ebisu_posix_tcp_socket_t TcpSocket;

void tcp_socket_make(TcpSocket* tcp, unsigned int to_recv, unsigned int to_send)
{
    ebisu_posix_tcp_socket_init(tcp, to_recv, to_send);
}

bool tcp_socket_make_options(TcpSocket* tcp, const ebisu_socket_options_t* options)
{
    return ebisu_posix_tcp_socket_init_options(tcp, options);
}

bool tcp_open(const TcpSocket* tcp)
{
    return tcp->socket >= 0;
}

ebisu_system_t* test_system()
{
    return ebisu_posix_system();
}
#endif

// The TCP socket's ops, and the same with a connect to the servers' host,
// whatever host it is given, for where the servers aren't this process's own:
// TLS checks the certificate for the host given.
struct Redirect {
    const ebisu_socket_ops_t* direct;
    ebisu_socket_ops_t redirected;

    explicit Redirect(const ebisu_socket_ops_t* ops) : direct(ops), redirected(*ops) {
        redirected.connect = connect;
    }

    static Redirect& of(const ebisu_socket_ops_t* ops) {
        static Redirect redirect(ops);
        return redirect;
    }

    static ebisu_sock_code_t connect(ebisu_socket_t* self, const char*, uint16_t port) {
        return of(nullptr).direct->connect(self, servers_host(), port);
    }
};

void redirect(TcpSocket* tcp)
{
    if (servers_host() != nullptr) {
        tcp->base.ops = &Redirect::of(tcp->base.ops).redirected;
    }
}

// A TCP socket with the timeouts, which reaches the servers.
void tcp_socket_init(TcpSocket* tcp, unsigned int to_recv, unsigned int to_send)
{
    tcp_socket_make(tcp, to_recv, to_send);
    redirect(tcp);
}

// The same from options.
bool tcp_socket_init_options(TcpSocket* tcp, const ebisu_socket_options_t* options)
{
    if (!tcp_socket_make_options(tcp, options)) {
        return false;
    }
    redirect(tcp);
    return true;
}

#if !PORT_SETS_RNG
// The application's random generator, which the library without a CTR_DRBG of
// its own takes: the system's, a device of its own for each call, as calls
// come from more than one thread at once.
int application_rng(void*, unsigned char* output, size_t length)
{
    std::random_device device;
    for (size_t i = 0; i < length; ++i) {
        output[i] = (unsigned char)device();
    }
    return 0;
}
#endif

#if defined(EBISU_TEST_TLS_MBEDTLS)
// Gives the configuration the application's random generator, where it has
// none of its own.
void give_rng(PORT(tls_t)* tls)
{
#if !PORT_SETS_RNG
    LIB(ssl_conf_rng)(PORT(tls_config)(tls), application_rng, nullptr);
#else
    (void)tls;
#endif
}
#else
// The application's random generator, where PolarSSL has none of its own, in
// a connection's setup.
void rng_setup(ssl_context* ssl, void*)
{
#if !PORT_SETS_RNG
    ssl_set_rng(ssl, application_rng, nullptr);
#else
    (void)ssl;
#endif
}

// Gives the configuration the application's random generator, where it has
// none of its own, in a setup that sets nothing else.
void give_rng(PORT(tls_t)* tls)
{
    PORT(tls_set_setup)(tls, rng_setup, nullptr);
}
#endif

// A configuration with the test's CA, and a random generator, unless told
// not to give it one it hasn't of its own. set_suites() sets the cipher suites
// for a test: in mbedTLS's configuration, or in the setup PolarSSL calls for
// each connection, as the application's.
struct Config {
    PORT(tls_t) tls;
#if defined(EBISU_TEST_TLS_POLARSSL)
    bool rng;
    const int* suites;
#endif
    explicit Config(bool with_rng = true) {
        const std::string& pem = ca_pem();
        REQUIRE( PORT(tls_init)(&tls, (const unsigned char*)pem.c_str(),
                    pem.size() + 1, nullptr) );
#if defined(EBISU_TEST_TLS_MBEDTLS)
        if (with_rng) {
            give_rng(&tls);
        }
#else
        rng = with_rng;
        suites = nullptr;
        PORT(tls_set_setup)(&tls, setup, this);
#endif
    }
    ~Config() {
        PORT(tls_free)(&tls);
    }
    void set_suites(const int* list) {
#if defined(EBISU_TEST_TLS_MBEDTLS)
        LIB(ssl_conf_ciphersuites)(PORT(tls_config)(&tls), list);
#else
        suites = list;
#endif
    }
#if defined(EBISU_TEST_TLS_POLARSSL)
    static void setup(ssl_context* ssl, void* userdata) {
        Config* config = static_cast<Config*>(userdata);
        if (config->rng) {
            rng_setup(ssl, nullptr);
        }
        if (config->suites != nullptr) {
            ssl_set_ciphersuites(ssl, config->suites);
        }
    }
#endif
};

// A server of localhost's certificate, issued by the CA, that serves as said,
// with the payload, of TLS max_version at the most.
ServerSpec serving(Serve serve, const std::string& payload = "",
        Version max_version = Version::any)
{
    ServerSpec spec;
    spec.serve = serve;
    spec.payload = payload;
    spec.max_version = max_version;
    return spec;
}

// A logger that keeps the lines it is given.
// Whether the library is built with a suite that has forward secrecy and
// authenticated encryption, by the suites' names.
bool has_strict_suite()
{
    for (const int* id = LIB(ssl_list_ciphersuites)(); *id != 0; ++id) {
        std::string name(LIB(ssl_get_ciphersuite_name)(*id));
        bool forward = name.find("TLS1-3-") == 0 || name.find("TLS-ECDHE-") == 0 ||
            name.find("TLS-DHE-") == 0;
        bool aead = name.find("-GCM-") != std::string::npos ||
            name.find("-CHACHA20-") != std::string::npos ||
            (name.find("-CCM") != std::string::npos && name.find("-CCM-8") == std::string::npos);
        if (forward && aead && name.find("PSK") == std::string::npos) {
            return true;
        }
    }
    return false;
}

const char CBC_SUITE[] = "TLS-ECDHE-ECDSA-WITH-AES-128-CBC-SHA256";
const char SUITE_WARNING[] = "a cipher suite without forward secrecy or without";
const char NO_STRICT_SUITE[] = "is built with none that has both";

struct Captured {
    ebisu_logger_t base;
    std::mutex lock;
    std::vector<std::string> lines;

    static void log(ebisu_logger_t* self, ebisu_log_level_t, const char* fmt, va_list args) {
        Captured* captured = (Captured*)self;
        char line[512];
        vsnprintf(line, sizeof(line), fmt, args);
        std::lock_guard<std::mutex> guard(captured->lock);
        captured->lines.push_back(line);
    }

    Captured() {
        static const ebisu_logger_ops_t ops = { log };
        base.ops = &ops;
    }

    bool has(const std::string& text) {
        std::lock_guard<std::mutex> guard(lock);
        for (const std::string& line : lines) {
            if (line.find(text) != std::string::npos) {
                return true;
            }
        }
        return false;
    }

    // Whether nothing was logged, but, by a library without a suite of
    // forward secrecy and authenticated encryption, the warning of the suite
    // a connection has.
    bool quiet() {
        std::lock_guard<std::mutex> guard(lock);
        if (has_strict_suite()) {
            return lines.empty();
        }
        for (const std::string& line : lines) {
            if (line.find(SUITE_WARNING) == std::string::npos) {
                return false;
            }
        }
        return true;
    }

    int count(const std::string& text) {
        std::lock_guard<std::mutex> guard(lock);
        int found = 0;
        for (const std::string& line : lines) {
            if (line.find(text) != std::string::npos) {
                ++found;
            }
        }
        return found;
    }
};

// The port's socket over the POSIX port's, with the given timeouts.
struct Client {
    TcpSocket tcp;
    PORT(socket_t) tls;
    ebisu_socket_t* sock;
    Captured logger;

    explicit Client(PORT(tls_t)* config, unsigned int to_recv = 5,
            unsigned int to_send = 5) {
        tcp_socket_init(&tcp, to_recv, to_send);
        PORT(socket_init)(&tls, &tcp.base, config);
        PORT(socket_set_logger)(&tls, &logger.base);
        sock = &tls.base;
    }

    // The handshake to a deadline of its own, as an application can set,
    // rather than each of its receives to the socket's receive timeout: a
    // test that keeps that short, for what it tests after, had its handshake
    // fail under valgrind on a busy machine.
    void handshake_within(unsigned int seconds) {
        PORT(socket_set_handshake_timeout)(&tls, test_system(), seconds);
    }

    ~Client() {
        sock->ops->close(sock);
#if defined(EBISU_TLS_RESUME)
        // What it kept, which closing keeps for the next connection.
        PORT(socket_set_session_resume)(&tls, nullptr);
#endif
    }

    ebisu_sock_code_t connect(uint16_t port, const char* host = "localhost") {
        return sock->ops->connect(sock, host, port);
    }

    ebisu_sock_error_t error(long* detail = nullptr) {
        long ignored = 0;
        return sock->ops->last_error(sock, detail != nullptr ? detail : &ignored);
    }

    void send(const std::string& data) {
        size_t sent = 0;
        REQUIRE( sock->ops->send(sock, data.data(), data.size(), &sent) == EBISU_SOCK_OK );
        REQUIRE( sent == data.size() );
    }

    // Up to length, with what recv returned.
    std::string recv(size_t length, ebisu_sock_code_t* code = nullptr) {
        std::vector<char> buffer(length);
        size_t received = 0;
        ebisu_sock_code_t result = sock->ops->recv(sock, buffer.data(), length, &received);
        if (code != nullptr) {
            *code = result;
        } else {
            REQUIRE( result == EBISU_SOCK_OK );
        }
        return std::string(buffer.data(), received);
    }
};

} // namespace

TEST_CASE( "The " KIND " socket connects, sends and receives over TLS" ) {
    Config config;
    Version max_version = Version::any;
    SECTION("TLS 1.3, as the server has it, with the session tickets it sends") {
    }
    SECTION("TLS 1.2, a server's highest") {
        max_version = Version::tls1_2;
    }
    TlsServer server(Certificate(), Serve::echo, 1, max_version);
    Client client(&config.tls);
    REQUIRE( client.connect(server.port()) == EBISU_SOCK_OK );
    client.send("hello");
    CHECK( client.recv(64) == "hello" );
    CHECK( client.error() == EBISU_SOCK_ERROR_NONE );
    CHECK( client.logger.quiet() );
}

#if defined(EBISU_TEST_TLS_MBEDTLS) && MBEDTLS_VERSION_MAJOR < 4 && defined(MBEDTLS_SSL_SESSION_TICKETS) && \
    defined(MBEDTLS_SSL_PROTO_TLS1_3) && defined(MBEDTLS_SSL_CLI_C)
// mbedTLS 3.6 returns a TLS 1.3 server's tickets from mbedtls_ssl_read() to an
// application that asks for them, through the configuration the socket gives,
// which the socket takes and drops. 4.x always handles them itself.
TEST_CASE( "The " KIND " socket takes the session tickets mbedTLS 3.6 returns, when asked to" ) {
    Config config;
    mbedtls_ssl_conf_tls13_enable_signal_new_session_tickets(
            PORT(tls_config)(&config.tls),
            MBEDTLS_SSL_TLS1_3_SIGNAL_NEW_SESSION_TICKETS_ENABLED);
    TlsServer server(Certificate(), Serve::echo);
    Client client(&config.tls);
    REQUIRE( client.connect(server.port()) == EBISU_SOCK_OK );
    client.send("tickets");
    CHECK( client.recv(64) == "tickets" );
}
#endif

TEST_CASE( "The " KIND " socket refuses a certificate its configuration's CA didn't issue" ) {
    Config config;
    TlsServer server(Certificate("localhost", now() - DAY, now() + DAY, true), Serve::nothing);
    Client client(&config.tls);
    REQUIRE( client.connect(server.port()) == EBISU_SOCK_FAIL );
    long detail = 0;
    CHECK( client.error(&detail) == EBISU_SOCK_ERROR_VERIFY );
    CHECK( (detail & TEST_BADCERT(NOT_TRUSTED)) != 0 );
#ifndef EBISU_NO_LOG
    CHECK( client.logger.has("server certificate for localhost refused") );
#endif
}

TEST_CASE( "The " KIND " socket refuses a certificate for another host" ) {
    Config config;
    TlsServer server(Certificate("other.example", now() - DAY, now() + DAY), Serve::nothing);
    Client client(&config.tls);
    REQUIRE( client.connect(server.port()) == EBISU_SOCK_FAIL );
    long detail = 0;
    CHECK( client.error(&detail) == EBISU_SOCK_ERROR_VERIFY );
    CHECK( (detail & TEST_BADCERT(CN_MISMATCH)) != 0 );
}

namespace {

// A configuration without CA certificates.
struct NoCaConfig {
    PORT(tls_t) tls;
    NoCaConfig() {
        REQUIRE( PORT(tls_init)(&tls, nullptr, 0, nullptr) );
        give_rng(&tls);
    }
    ~NoCaConfig() {
        PORT(tls_free)(&tls);
    }
};

// Self-signed, for another name, and expired: nothing a CA would pass.
Certificate own_certificate()
{
    return Certificate("other.example", now() - 60 * DAY, now() - 30 * DAY, true);
}

} // namespace

TEST_CASE( "The " KIND " socket checks a certificate's chain without its name, when asked" ) {
    Config config;
    REQUIRE( PORT(tls_set_verify)(&config.tls, EBISU_TLS_VERIFY_CHAIN, nullptr) );

    SECTION("one the CA issued for another name is taken") {
        TlsServer server(Certificate("other.example", now() - DAY, now() + DAY), Serve::nothing);
        Client client(&config.tls);
        CHECK( client.connect(server.port()) == EBISU_SOCK_OK );
    }

    SECTION("one self-signed is still refused") {
        TlsServer server(Certificate("localhost", now() - DAY, now() + DAY, true), Serve::nothing);
        Client client(&config.tls);
        REQUIRE( client.connect(server.port()) == EBISU_SOCK_FAIL );
        long detail = 0;
        CHECK( client.error(&detail) == EBISU_SOCK_ERROR_VERIFY );
        CHECK( (detail & TEST_BADCERT(NOT_TRUSTED)) != 0 );
    }

    SECTION("one expired is still refused") {
        TlsServer server(Certificate("other.example", now() - 60 * DAY, now() - 30 * DAY),
                Serve::nothing);
        Client client(&config.tls);
        REQUIRE( client.connect(server.port()) == EBISU_SOCK_FAIL );
        long detail = 0;
        CHECK( client.error(&detail) == EBISU_SOCK_ERROR_VERIFY );
        CHECK( (detail & TEST_BADCERT(EXPIRED)) != 0 );
    }
}

TEST_CASE( "The " KIND " socket takes a pinned certificate, whatever else it is" ) {
    Certificate cert = own_certificate();
    NoCaConfig config;
    // Two pins, and another; the server holds the certificate.
    TlsServer server(cert, Serve::nothing, 3);

    for (const Pin& pin : { cert.pin(), cert.public_key_pin() }) {
        REQUIRE( PORT(tls_set_verify)(&config.tls, EBISU_TLS_VERIFY_PIN, pin.data()) );
        Client client(&config.tls);
        CHECK( client.connect(server.port()) == EBISU_SOCK_OK );
    }

    SECTION("and refuses another") {
        Pin pin = cert.public_key_pin();
        pin[EBISU_TLS_PIN_SIZE - 1] ^= 0x80;
        REQUIRE( PORT(tls_set_verify)(&config.tls, EBISU_TLS_VERIFY_PIN, pin.data()) );
        Client client(&config.tls);
        REQUIRE( client.connect(server.port()) == EBISU_SOCK_FAIL );
        long detail = 0;
        CHECK( client.error(&detail) == EBISU_SOCK_ERROR_VERIFY );
        CHECK( (detail & TEST_BADCERT(OTHER)) != 0 );
#ifndef EBISU_NO_LOG
        CHECK( client.logger.has(
                    "server certificate for localhost refused: neither it nor its public key has the pin") );
#endif
    }
}

TEST_CASE( "The " KIND " socket takes any certificate when asked to check none, with a warning" ) {
    NoCaConfig config;
    TlsServer server(own_certificate(), Serve::echo);
    REQUIRE( PORT(tls_set_verify)(&config.tls, EBISU_TLS_VERIFY_NONE, nullptr) );
    Client client(&config.tls);
    REQUIRE( client.connect(server.port()) == EBISU_SOCK_OK );
    client.send("hello");
    CHECK( client.recv(5) == "hello" );
#ifndef EBISU_NO_LOG
    CHECK( client.logger.has("connected to localhost without verifying its certificate.") );
#endif
}

TEST_CASE( "A TLS configuration without CA certificates takes no server's in full" ) {
    NoCaConfig config;
    TlsServer server(Certificate(), Serve::nothing);
    Client client(&config.tls);
    REQUIRE( client.connect(server.port()) == EBISU_SOCK_FAIL );
    CHECK( client.error() == EBISU_SOCK_ERROR_VERIFY );
}

TEST_CASE( "A TLS configuration refuses a mode it can't take, as it was" ) {
    Config config;
    CHECK_FALSE( PORT(tls_set_verify)(&config.tls, EBISU_TLS_VERIFY_PIN, nullptr) );
    CHECK_FALSE( PORT(tls_set_verify)(&config.tls, (ebisu_tls_verify_t)42, nullptr) );
    TlsServer server(Certificate("other.example", now() - DAY, now() + DAY), Serve::nothing);
    Client client(&config.tls);
    REQUIRE( client.connect(server.port()) == EBISU_SOCK_FAIL );
    long detail = 0;
    CHECK( client.error(&detail) == EBISU_SOCK_ERROR_VERIFY );
    CHECK( (detail & TEST_BADCERT(CN_MISMATCH)) != 0 );
}

TEST_CASE( "The " KIND " socket checks the certificates' dates at the clock's time" ) {
    Config config;
    const time_t now = tls_test::now();
    ebisu_server_clock_t clock;
    REQUIRE( ebisu_server_clock_init(&clock, test_system()) );
    auto expired = [now] { return Certificate("localhost", now - 60 * DAY, now - 30 * DAY); };
    auto not_yet = [now] { return Certificate("localhost", now + 30 * DAY, now + 60 * DAY); };

    SECTION("an expired one, at a time the clock has, is refused") {
        REQUIRE( ebisu_server_clock_set_time(&clock, now) );
        TlsServer server(expired(), Serve::nothing);
        Client client(&config.tls);
        PORT(socket_set_clock)(&client.tls, &clock.base);
        REQUIRE( client.connect(server.port()) == EBISU_SOCK_FAIL );
        long detail = 0;
        CHECK( client.error(&detail) == EBISU_SOCK_ERROR_VERIFY );
        CHECK( (detail & TEST_BADCERT(EXPIRED)) != 0 );
    }
    SECTION("an expired one, before the clock's floor, is refused") {
        ebisu_server_clock_set_floor(&clock, now);
        TlsServer server(expired(), Serve::nothing);
        Client client(&config.tls);
        PORT(socket_set_clock)(&client.tls, &clock.base);
        REQUIRE( client.connect(server.port()) == EBISU_SOCK_FAIL );
        long detail = 0;
        CHECK( client.error(&detail) == EBISU_SOCK_ERROR_VERIFY );
        CHECK( (detail & TEST_BADCERT(EXPIRED)) != 0 );
    }
    SECTION("one not valid yet, at a time the clock has, is refused, and the time forgotten") {
        REQUIRE( ebisu_server_clock_set_time(&clock, now) );
        TlsServer server(not_yet(), Serve::nothing);
        Client client(&config.tls);
        PORT(socket_set_clock)(&client.tls, &clock.base);
        REQUIRE( client.connect(server.port()) == EBISU_SOCK_FAIL );
        long detail = 0;
        CHECK( client.error(&detail) == EBISU_SOCK_ERROR_VERIFY );
        CHECK( (detail & TEST_BADCERT(FUTURE)) != 0 );
        int64_t time_now = 0;
        CHECK_FALSE( ebisu_clock_get_time(&clock.base, &time_now) );
    }
    SECTION("one not valid yet that the CA doesn't lead to is refused, and the clock keeps its time") {
        REQUIRE( ebisu_server_clock_set_time(&clock, now) );
        TlsServer server(Certificate("localhost", now + 30 * DAY, now + 60 * DAY, true), Serve::nothing);
        Client client(&config.tls);
        PORT(socket_set_clock)(&client.tls, &clock.base);
        REQUIRE( client.connect(server.port()) == EBISU_SOCK_FAIL );
        long detail = 0;
        CHECK( client.error(&detail) == EBISU_SOCK_ERROR_VERIFY );
        CHECK( (detail & TEST_BADCERT(FUTURE)) != 0 );
        CHECK( (detail & TEST_BADCERT(NOT_TRUSTED)) != 0 );
        int64_t time_now = 0;
        CHECK( ebisu_clock_get_time(&clock.base, &time_now) );
    }
    SECTION("one not valid yet for another host is refused, and the clock keeps its time") {
        REQUIRE( ebisu_server_clock_set_time(&clock, now) );
        TlsServer server(Certificate("other.example", now + 30 * DAY, now + 60 * DAY), Serve::nothing);
        Client client(&config.tls);
        PORT(socket_set_clock)(&client.tls, &clock.base);
        REQUIRE( client.connect(server.port()) == EBISU_SOCK_FAIL );
        long detail = 0;
        CHECK( client.error(&detail) == EBISU_SOCK_ERROR_VERIFY );
        CHECK( (detail & TEST_BADCERT(FUTURE)) != 0 );
        CHECK( (detail & TEST_BADCERT(CN_MISMATCH)) != 0 );
        int64_t time_now = 0;
        CHECK( ebisu_clock_get_time(&clock.base, &time_now) );
    }
    SECTION("one not valid yet for another host, with the host not checked, is refused, and the time forgotten") {
        REQUIRE( PORT(tls_set_verify)(&config.tls, EBISU_TLS_VERIFY_CHAIN, nullptr) );
        REQUIRE( ebisu_server_clock_set_time(&clock, now) );
        TlsServer server(Certificate("other.example", now + 30 * DAY, now + 60 * DAY), Serve::nothing);
        Client client(&config.tls);
        PORT(socket_set_clock)(&client.tls, &clock.base);
        REQUIRE( client.connect(server.port()) == EBISU_SOCK_FAIL );
        long detail = 0;
        CHECK( client.error(&detail) == EBISU_SOCK_ERROR_VERIFY );
        int64_t time_now = 0;
        CHECK_FALSE( ebisu_clock_get_time(&clock.base, &time_now) );
    }
    SECTION("one not valid yet, with only the clock's floor, which it may have been issued since, is taken") {
        ebisu_server_clock_set_floor(&clock, now);
        TlsServer server(not_yet(), Serve::echo);
        Client client(&config.tls);
        PORT(socket_set_clock)(&client.tls, &clock.base);
        REQUIRE( client.connect(server.port()) == EBISU_SOCK_OK );
        client.send("floor");
        CHECK( client.recv(64) == "floor" );
    }
    SECTION("one not valid yet at the system's time, valid at the clock's, is taken") {
        REQUIRE( ebisu_server_clock_set_time(&clock, now + 45 * DAY) );
        TlsServer server(not_yet(), Serve::echo);
        Client client(&config.tls);
        PORT(socket_set_clock)(&client.tls, &clock.base);
        REQUIRE( client.connect(server.port()) == EBISU_SOCK_OK );
        client.send("clock");
        CHECK( client.recv(64) == "clock" );
    }
    SECTION("one not valid yet, at the system's clock's time, is refused, and the clock keeps it") {
        ebisu_clock_t* system_clock = ebisu_system_clock(test_system());
        TlsServer server(not_yet(), Serve::nothing);
        Client client(&config.tls);
        PORT(socket_set_clock)(&client.tls, system_clock);
        REQUIRE( client.connect(server.port()) == EBISU_SOCK_FAIL );
        long detail = 0;
        CHECK( client.error(&detail) == EBISU_SOCK_ERROR_VERIFY );
        CHECK( (detail & TEST_BADCERT(FUTURE)) != 0 );
        int64_t time_now = 0;
        CHECK( ebisu_clock_get_time(system_clock, &time_now) );
    }
}

#if defined(TEST_HAVE_TIME)
TEST_CASE( "The " KIND " socket without a clock checks the dates at the system's time" ) {
    Config config;
    const time_t now = tls_test::now();
    SECTION("an expired one is refused") {
        TlsServer server(Certificate("localhost", now - 60 * DAY, now - 30 * DAY), Serve::nothing);
        Client client(&config.tls);
        REQUIRE( client.connect(server.port()) == EBISU_SOCK_FAIL );
        long detail = 0;
        CHECK( client.error(&detail) == EBISU_SOCK_ERROR_VERIFY );
        CHECK( (detail & TEST_BADCERT(EXPIRED)) != 0 );
    }
    SECTION("one not valid yet is refused") {
        TlsServer server(Certificate("localhost", now + 30 * DAY, now + 60 * DAY), Serve::nothing);
        Client client(&config.tls);
        REQUIRE( client.connect(server.port()) == EBISU_SOCK_FAIL );
        long detail = 0;
        CHECK( client.error(&detail) == EBISU_SOCK_ERROR_VERIFY );
        CHECK( (detail & TEST_BADCERT(FUTURE)) != 0 );
    }
}
#else
TEST_CASE( "The " KIND " socket without a clock or the system's time doesn't connect" ) {
    Config config;
    TlsServer server(Certificate(), Serve::nothing);
    Client client(&config.tls);
    REQUIRE( client.connect(server.port()) == EBISU_SOCK_FAIL );
    CHECK( client.error() == EBISU_SOCK_ERROR_TLS );
    CHECK( server.handshakes() == 0 );
}
#endif

#if !PORT_SETS_RNG
TEST_CASE( "The " KIND " socket without a random generator doesn't connect, and says why" ) {
    Config config(false);
    TlsServer server(Certificate(), Serve::nothing);
    Client client(&config.tls);
    REQUIRE( client.connect(server.port()) == EBISU_SOCK_FAIL );
    long detail = 0;
    CHECK( client.error(&detail) == EBISU_SOCK_ERROR_TLS );
    CHECK( detail == TEST_ERR(SSL_NO_RNG) );
    CHECK( client.logger.has("no random generator for TLS with localhost") );
    CHECK( server.handshakes() == 0 );
}
#endif

TEST_CASE( "The " KIND " socket's receive times out, and the connection goes on" ) {
    Config config;
    // "late", once the receive has timed out.
    TlsServer server(serving(Serve::write_when_released, "late"));
    Client client(&config.tls, 1);
    client.handshake_within(30);
    REQUIRE( client.connect(server.port()) == EBISU_SOCK_OK );
    ebisu_sock_code_t code;
    client.recv(64, &code);
    REQUIRE( code == EBISU_SOCK_FAIL );
    CHECK( client.sock->ops->recv_timed_out(client.sock) );
    CHECK( client.error() == EBISU_SOCK_ERROR_TIMEOUT );
    // Not a failure to log.
    CHECK( client.logger.quiet() );
    server.release();
    CHECK( client.recv(64) == "late" );
    CHECK_FALSE( client.sock->ops->recv_timed_out(client.sock) );
}

// A read of nothing returns nothing, which is no end of the stream: what comes
// after it is read as ever.
TEST_CASE( "The " KIND " socket's recv of no bytes isn't the end of the stream" ) {
    Config config;
    TlsServer server(serving(Serve::write, "data"));
    Client client(&config.tls);
    REQUIRE( client.connect(server.port()) == EBISU_SOCK_OK );
    char buffer[1];
    size_t received = 1;
    CHECK( client.sock->ops->recv(client.sock, buffer, 0, &received) == EBISU_SOCK_OK );
    CHECK( received == 0 );
    CHECK( client.recv(64) == "data" );
}

TEST_CASE( "The " KIND " socket's recv_wait waits for something for recv to return" ) {
    Config config;
    // One record, once released.
    TlsServer server(serving(Serve::write_when_released, "abcdef"));
    // A receive that times out soon, for the tickets below.
    Client client(&config.tls, 1);
    client.handshake_within(30);
    REQUIRE( client.sock->ops->recv_wait != nullptr );
    REQUIRE( client.connect(server.port()) == EBISU_SOCK_OK );
    // Whatever of the handshake is still to come, as TLS 1.3's tickets.
    while (client.sock->ops->recv_wait(client.sock, 200)) {
        ebisu_sock_code_t code;
        REQUIRE( client.recv(64, &code).empty() );
        REQUIRE( code == EBISU_SOCK_FAIL );
    }
    // Nothing for its timeout.
    auto start = std::chrono::steady_clock::now();
    CHECK_FALSE( client.sock->ops->recv_wait(client.sock, 300) );
    CHECK( std::chrono::steady_clock::now() - start >= std::chrono::milliseconds(250) );
    server.release();
    CHECK( client.sock->ops->recv_wait(client.sock, 5000) );
    CHECK( client.recv(2) == "ab" );
    // The rest of the record, decrypted, which the socket under it no longer
    // has: no wait.
    start = std::chrono::steady_clock::now();
    CHECK( client.sock->ops->recv_wait(client.sock, 5000) );
    CHECK( std::chrono::steady_clock::now() - start < std::chrono::milliseconds(1000) );
    CHECK( client.recv(64) == "cdef" );
}

// A record that carries nothing for recv to return, in TLS 1.2, which the
// server is held to: a server's HelloRequest, which the socket declines with a
// warning alert. recv_wait asked the socket under it alone, so it took the
// record for something to return, and recv then waited for its whole timeout.
// While a request's body is being sent, khc asks it whether the server has
// answered early. PolarSSL before 1.3.9 gave the HelloRequest it declined
// from ssl_read() as data, the message's four bytes, as its ChangeLog says:
// recv_wait took them for data too.
TEST_CASE( "The " KIND " socket's recv_wait doesn't take a record without data for data" ) {
    Config config;
    // The HelloRequest, then "ok" once released.
    TlsServer server(serving(Serve::hello_request_then_wait, "", Version::tls1_2));
    Client client(&config.tls, 1);
    client.handshake_within(30);
    REQUIRE( client.sock->ops->recv_wait != nullptr );
    REQUIRE( client.connect(server.port()) == EBISU_SOCK_OK );
    bool asked = false;
    REQUIRE( server.progress(&asked) );
    REQUIRE( asked );
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    const auto start = std::chrono::steady_clock::now();
    CHECK_FALSE( client.sock->ops->recv_wait(client.sock, 300) );
    const auto waited = std::chrono::steady_clock::now() - start;
    CHECK( waited >= std::chrono::milliseconds(250) );
    CHECK( waited < std::chrono::milliseconds(2000) );
    CHECK_FALSE( client.sock->ops->recv_wait(client.sock, 0) );
    server.release();
    // The data after it.
    CHECK( client.sock->ops->recv_wait(client.sock, 5000) );
    CHECK( client.recv(64) == "ok" );
}

// PolarSSL before 1.3.9 gave the HelloRequest it declined from ssl_read() as
// data, and recv returned its four bytes, all zeros, for the server's.
TEST_CASE( "The " KIND " socket's recv doesn't return a HelloRequest as data" ) {
    Config config;
    // The HelloRequest, then "ok".
    TlsServer server(serving(Serve::hello_request, "", Version::tls1_2));
    Client client(&config.tls);
    REQUIRE( client.connect(server.port()) == EBISU_SOCK_OK );
    bool asked = false;
    REQUIRE( server.progress(&asked) );
    REQUIRE( asked );
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    SECTION("read whole") {
        CHECK( client.recv(64) == "ok" );
    }
    SECTION("read a byte at a time") {
        CHECK( client.recv(1) == "o" );
        CHECK( client.recv(1) == "k" );
    }
}

// recv_wait reads ahead of recv: the first byte of data, or the end of the
// stream or a failure first. recv returns what reading it would have.
TEST_CASE( "The " KIND " socket's recv returns what its recv_wait came to first" ) {
    Config config;
    char buffer[64];

    SECTION("data, whole, though recv_wait read its first byte") {
        TlsServer server(serving(Serve::write_when_released, "hello"));
        Client client(&config.tls, 1);
        client.handshake_within(30);
        REQUIRE( client.connect(server.port()) == EBISU_SOCK_OK );
        server.release();
        CHECK( client.sock->ops->recv_wait(client.sock, 5000) );
        CHECK( client.sock->ops->recv_wait(client.sock, 0) );
        CHECK( client.recv(1) == "h" );
        CHECK( client.recv(64) == "ello" );
    }

    SECTION("a record that doesn't decrypt") {
        TlsServer server(serving(Serve::bad_record_when_released));
        Client client(&config.tls, 1);
        client.handshake_within(30);
        REQUIRE( client.connect(server.port()) == EBISU_SOCK_OK );
        server.release();
        CHECK( client.sock->ops->recv_wait(client.sock, 5000) );
        size_t received = 1;
        CHECK( client.sock->ops->recv(client.sock, buffer, sizeof(buffer), &received) == EBISU_SOCK_FAIL );
        CHECK( received == 0 );
        CHECK( client.error() == EBISU_SOCK_ERROR_TLS );
        CHECK_FALSE( client.sock->ops->recv_timed_out(client.sock) );
    }

    SECTION("a reset") {
        TlsServer server(serving(Serve::reset_when_released));
        Client client(&config.tls, 1);
        client.handshake_within(30);
        REQUIRE( client.connect(server.port()) == EBISU_SOCK_OK );
        server.release();
        // False where SO_LINGER can't be set, as under qemu-arm's emulation
        // of Linux, which doesn't have it.
        bool reset = true;
        server.progress(&reset);
        if (!reset) {
            SKIP( "SO_LINGER can't be set here: no reset to check" );
        }
        CHECK( client.sock->ops->recv_wait(client.sock, 5000) );
        size_t received = 1;
        CHECK( client.sock->ops->recv(client.sock, buffer, sizeof(buffer), &received) == EBISU_SOCK_FAIL );
        CHECK( received == 0 );
        CHECK( client.error() != EBISU_SOCK_ERROR_NONE );
        CHECK_FALSE( client.sock->ops->recv_timed_out(client.sock) );
#if defined(EBISU_TEST_TLS_MBEDTLS) && !defined(EBISU_NO_LOG)
        // The port's own error for the socket under it, which mbedTLS built
        // without MBEDTLS_NET_C, as ESP-IDF builds it, has no text for.
        CHECK( client.logger.has("failed to receive from the server: -0x004c the socket it is "
                    "over failed to receive") );
#endif
    }
}

TEST_CASE( "The " KIND " socket over a socket without recv_wait has none" ) {
    Config config;
    TcpSocket tcp;
    tcp_socket_init(&tcp, 5, 5);
    ebisu_socket_ops_t without = *tcp.base.ops;
    without.recv_wait = nullptr;
    tcp.base.ops = &without;
    PORT(socket_t) tls;
    PORT(socket_init)(&tls, &tcp.base, &config.tls);
    CHECK( tls.base.ops->recv_wait == nullptr );
}

TEST_CASE( "The " KIND " socket fails a handshake with a server that doesn't speak TLS" ) {
    Config config;
    ServerSpec spec = serving(Serve::http_400);
    spec.plain = true;
    TlsServer server(spec);
    Client client(&config.tls);
    REQUIRE( client.connect(server.port()) == EBISU_SOCK_FAIL );
    long detail = 0;
    ebisu_sock_error_t error = client.error(&detail);
    CHECK( error == EBISU_SOCK_ERROR_TLS );
    CHECK( detail < 0 );
#ifndef EBISU_NO_LOG
    CHECK( client.logger.has("TLS handshake failed with localhost") );
#endif
}

TEST_CASE( "The " KIND " sockets of a configuration connect on several threads at once" ) {
    Config config;
    const int threads = 4;
    const int each = 3;
    TlsServer server(Certificate(), Serve::echo, threads * each);
    std::atomic<int> echoed(0);
    std::vector<std::thread> clients;
    for (int t = 0; t < threads; ++t) {
        clients.emplace_back([&config, &server, &echoed, t] {
            for (int i = 0; i < each; ++i) {
                TcpSocket tcp;
                PORT(socket_t) tls;
                tcp_socket_init(&tcp, 10, 10);
                PORT(socket_init)(&tls, &tcp.base, &config.tls);
                if (tls.base.ops->connect(&tls.base, "localhost", server.port()) != EBISU_SOCK_OK) {
                    continue;
                }
                std::string message = "thread " + std::to_string(t) + " " + std::to_string(i);
                size_t sent = 0;
                char buffer[64];
                size_t received = 0;
                if (tls.base.ops->send(&tls.base, message.data(), message.size(), &sent) ==
                        EBISU_SOCK_OK &&
                        tls.base.ops->recv(&tls.base, buffer, sizeof(buffer), &received) ==
                        EBISU_SOCK_OK &&
                        std::string(buffer, received) == message) {
                    ++echoed;
                }
                tls.base.ops->close(&tls.base);
            }
        });
    }
    for (std::thread& client : clients) {
        client.join();
    }
    CHECK( echoed == threads * each );
}

TEST_CASE( "A TLS configuration whose CA certificates can't be parsed fails" ) {
    const unsigned char garbage[] = "-----BEGIN CERTIFICATE-----\nnot one\n-----END CERTIFICATE-----\n";
    PORT(tls_t) tls;
    int error = 0;
    CHECK_FALSE( PORT(tls_init)(&tls, garbage, sizeof(garbage), &error) );
    CHECK( error < 0 );
}

namespace {

const char MISMATCH_HINT[] =
    "localhost may take only TLS older than 1.2, or none of the cipher suites the "
    "configuration offers.";

}

// A server older than the configuration, or with none of its suites, answered
// with the library's fatal alert alone.
TEST_CASE( "The " KIND " socket says when the server has no TLS version or suite in common with it" ) {
    Config config;
    SECTION("a server of TLS 1.0 or 1.1 alone") {
        for (Version version : { Version::tls1_0, Version::tls1_1 }) {
            CAPTURE( (int)version );
            ServerSpec spec = serving(Serve::nothing);
            spec.min_version = version;
            spec.max_version = version;
            // Security level 0, where TLS 1.0 and 1.1 still are.
            spec.ciphers = "AES128-SHA:@SECLEVEL=0";
            TlsServer server(spec);
            Client client(&config.tls);
            REQUIRE( client.connect(server.port()) == EBISU_SOCK_FAIL );
            long detail = 0;
            CHECK( client.error(&detail) == EBISU_SOCK_ERROR_TLS_MISMATCH );
            CHECK( detail < 0 );
#ifdef EBISU_NO_LOG
            CHECK( client.logger.quiet() );
#else
            CHECK( client.logger.has("TLS handshake failed with localhost") );
            CHECK( client.logger.has(MISMATCH_HINT) );
#endif
        }
    }
    SECTION("each alert that says so, and no other") {
        // handshake_failure, protocol_version, insufficient_security; and
        // internal_error, which doesn't.
        for (unsigned char description : { 40, 70, 71, 80 }) {
            CAPTURE( (int)description );
            ServerSpec spec = serving(Serve::alert);
            spec.alert = description;
            spec.plain = true;
            TlsServer server(spec);
            Client client(&config.tls);
            REQUIRE( client.connect(server.port()) == EBISU_SOCK_FAIL );
            long detail = 0;
            CHECK( client.error(&detail) ==
                    (description == 80 ? EBISU_SOCK_ERROR_TLS : EBISU_SOCK_ERROR_TLS_MISMATCH) );
            CHECK( detail == TEST_ERR(SSL_FATAL_ALERT_MESSAGE) );
        }
    }
    SECTION("a server that answers in TLS 1.0, which " KIND " refuses itself") {
        ServerSpec spec = serving(Serve::tls10_hello);
        spec.plain = true;
        TlsServer server(spec);
        Client client(&config.tls);
        REQUIRE( client.connect(server.port()) == EBISU_SOCK_FAIL );
        long detail = 0;
        CHECK( client.error(&detail) == EBISU_SOCK_ERROR_TLS_MISMATCH );
        CHECK( detail == TEST_ERR_OLD_VERSION );
#ifndef EBISU_NO_LOG
        CHECK( client.logger.has(MISMATCH_HINT) );
#endif
    }
    SECTION("a server of TLS 1.2 without the configuration's suites") {
        static const int suites[] = { TEST_SUITE(ECDHE_RSA_WITH_AES_128_GCM_SHA256), 0 };
        config.set_suites(suites);
        ServerSpec spec = serving(Serve::nothing, "", Version::tls1_2);
        spec.ciphers = "ECDHE-RSA-AES256-GCM-SHA384";
        TlsServer server(spec);
        Client client(&config.tls);
        REQUIRE( client.connect(server.port()) == EBISU_SOCK_FAIL );
        CHECK( client.error() == EBISU_SOCK_ERROR_TLS_MISMATCH );
#ifndef EBISU_NO_LOG
        CHECK( client.logger.has(MISMATCH_HINT) );
#endif
    }
    SECTION("but not a server that isn't TLS") {
        ServerSpec spec = serving(Serve::http_400);
        spec.plain = true;
        TlsServer server(spec);
        Client client(&config.tls);
        REQUIRE( client.connect(server.port()) == EBISU_SOCK_FAIL );
        CHECK( client.error() == EBISU_SOCK_ERROR_TLS );
        CHECK_FALSE( client.logger.has("may take only") );
    }
    SECTION("nor a certificate refused") {
        TlsServer server(Certificate("other.example", now() - DAY, now() + DAY), Serve::nothing);
        Client client(&config.tls);
        REQUIRE( client.connect(server.port()) == EBISU_SOCK_FAIL );
        CHECK( client.error() == EBISU_SOCK_ERROR_VERIFY );
        CHECK_FALSE( client.logger.has("may take only") );
    }
}

// The library matches the host against a certificate's subjectAltNames, and its
// commonName when it has none, as OpenSSL did before 4.1.
TEST_CASE( "The " KIND " socket takes a host's commonName for its name without a subjectAltName" ) {
    Config config;
    Certificate cn_only("localhost", now() - DAY, now() + DAY, false, false, "");
    TlsServer server(cn_only, Serve::echo);
    Client client(&config.tls);
    REQUIRE( client.connect(server.port()) == EBISU_SOCK_OK );
    client.send("hello");
    CHECK( client.recv(64) == "hello" );

    // And still refuses another name.
    TlsServer other(Certificate("other.example", now() - DAY, now() + DAY, false, false, ""),
            Serve::nothing);
    Client refused(&config.tls);
    CHECK( refused.connect(other.port()) == EBISU_SOCK_FAIL );
    CHECK( refused.error() == EBISU_SOCK_ERROR_VERIFY );
}

TEST_CASE( "The " KIND " socket offers the suites with forward secrecy and authenticated encryption, if " KIND " has any" ) {
    Config config;
    bool strict = has_strict_suite();
    CAPTURE( strict );
    SECTION("a server of AES in CBC mode alone is refused, or, by " KIND " without the others, taken with a warning, once") {
        ServerSpec spec = serving(Serve::echo, "", Version::tls1_2);
        spec.connections = 2;
        spec.ciphers = "ECDHE-ECDSA-AES128-SHA256:@SECLEVEL=0";
        TlsServer server(spec);
        Client client(&config.tls);
        if (strict) {
            REQUIRE( client.connect(server.port()) == EBISU_SOCK_FAIL );
            CHECK( client.error() == EBISU_SOCK_ERROR_TLS_MISMATCH );
            CHECK( client.logger.count(SUITE_WARNING) == 0 );
        } else {
            REQUIRE( client.connect(server.port()) == EBISU_SOCK_OK );
            CHECK( std::string(PORT(socket_get_cipher)(&client.tls)) == CBC_SUITE );
            REQUIRE( client.sock->ops->close(client.sock) == EBISU_SOCK_OK );
            REQUIRE( client.connect(server.port()) == EBISU_SOCK_OK );
#ifndef EBISU_NO_LOG
            CHECK( client.logger.count(SUITE_WARNING) == 1 );
            CHECK( client.logger.count(std::string(CBC_SUITE) + ", " + SUITE_WARNING) == 1 );
            CHECK( client.logger.count(NO_STRICT_SUITE) == 1 );
#endif
        }
    }
    SECTION("a server of a cipher other than AES alone is refused, whichever " KIND " it is") {
        // Camellia in CBC mode, which the library has by default.
        ServerSpec spec = serving(Serve::nothing, "", Version::tls1_2);
        spec.ciphers = "ECDHE-ECDSA-CAMELLIA128-SHA256:@SECLEVEL=0";
        TlsServer server(spec);
        Client client(&config.tls);
        REQUIRE( client.connect(server.port()) == EBISU_SOCK_FAIL );
        CHECK( client.error() == EBISU_SOCK_ERROR_TLS_MISMATCH );
    }
    // Only where the library has one of them.
    if (strict) SECTION("a server of both kinds gives one of them, without a warning") {
        // The server's order, the one without first.
        ServerSpec spec = serving(Serve::echo, "", Version::tls1_2);
        spec.ciphers = "ECDHE-ECDSA-AES128-SHA256:ECDHE-ECDSA-AES128-GCM-SHA256:@SECLEVEL=0";
        spec.server_preference = true;
        TlsServer server(spec);
        Client client(&config.tls);
        REQUIRE( client.connect(server.port()) == EBISU_SOCK_OK );
        CHECK( std::string(PORT(socket_get_cipher)(&client.tls)) ==
                "TLS-ECDHE-ECDSA-WITH-AES-128-GCM-SHA256" );
        CHECK( client.logger.count(SUITE_WARNING) == 0 );
    }
    SECTION("the application's suites are taken, with the warning, once a socket, for one without") {
        // One every build the tests run with has.
        static const int suites[] = { TEST_SUITE(ECDHE_ECDSA_WITH_AES_128_CBC_SHA256), 0 };
        const int* has = LIB(ssl_list_ciphersuites)();
        while (*has != 0 && *has != suites[0]) {
            ++has;
        }
        REQUIRE( *has == suites[0] );
        config.set_suites(suites);
        ServerSpec spec = serving(Serve::echo, "", Version::tls1_2);
        spec.connections = 2;
        spec.ciphers = "ECDHE-ECDSA-AES128-GCM-SHA256:ECDHE-ECDSA-AES128-SHA256:@SECLEVEL=0";
        TlsServer server(spec);
        Client client(&config.tls);
        REQUIRE( client.connect(server.port()) == EBISU_SOCK_OK );
        CHECK( std::string(PORT(socket_get_cipher)(&client.tls)) == CBC_SUITE );
        REQUIRE( client.sock->ops->close(client.sock) == EBISU_SOCK_OK );
        REQUIRE( client.connect(server.port()) == EBISU_SOCK_OK );
#ifndef EBISU_NO_LOG
        CHECK( client.logger.count(SUITE_WARNING) == 1 );
        CHECK( client.logger.count(NO_STRICT_SUITE) == (strict ? 0 : 1) );
#endif
    }
}

TEST_CASE( "The " KIND " socket gives the TLS version and cipher suite its connection negotiated" ) {
    Config config;
    {
        Client client(&config.tls);
        CHECK( PORT(socket_get_protocol)(&client.tls) == nullptr );
        CHECK( PORT(socket_get_cipher)(&client.tls) == nullptr );
    }
    SECTION("TLS 1.2") {
        // The tests' keys are of P-256.
        bool strict = has_strict_suite();
        ServerSpec spec = serving(Serve::echo, "", Version::tls1_2);
        spec.ciphers = strict ? "ECDHE-ECDSA-AES128-GCM-SHA256" :
            "ECDHE-ECDSA-AES128-SHA256:@SECLEVEL=0";
        TlsServer server(spec);
        Client client(&config.tls);
        REQUIRE( client.connect(server.port()) == EBISU_SOCK_OK );
        REQUIRE( PORT(socket_get_protocol)(&client.tls) != nullptr );
        CHECK( std::string(PORT(socket_get_protocol)(&client.tls)) == "TLSv1.2" );
        REQUIRE( PORT(socket_get_cipher)(&client.tls) != nullptr );
        CHECK( std::string(PORT(socket_get_cipher)(&client.tls)) ==
                (strict ? "TLS-ECDHE-ECDSA-WITH-AES-128-GCM-SHA256" : CBC_SUITE) );
        client.send("hello");
        CHECK( client.recv(64) == "hello" );
        REQUIRE( client.sock->ops->close(client.sock) == EBISU_SOCK_OK );
        CHECK( PORT(socket_get_protocol)(&client.tls) == nullptr );
        CHECK( PORT(socket_get_cipher)(&client.tls) == nullptr );
    }
#if TEST_TLS13
    SECTION("TLS 1.3, where mbedTLS has it") {
        TlsServer server(Certificate(), Serve::echo);
        Client client(&config.tls);
        REQUIRE( client.connect(server.port()) == EBISU_SOCK_OK );
        REQUIRE( PORT(socket_get_protocol)(&client.tls) != nullptr );
        CHECK( std::string(PORT(socket_get_protocol)(&client.tls)) == "TLSv1.3" );
        REQUIRE( PORT(socket_get_cipher)(&client.tls) != nullptr );
        CAPTURE( PORT(socket_get_cipher)(&client.tls) );
        CHECK( std::string(PORT(socket_get_cipher)(&client.tls)).find("TLS1-3-") == 0 );
        client.send("hello");
        CHECK( client.recv(64) == "hello" );
    }
#endif
    SECTION("nothing after a connect that failed") {
        TlsServer server(Certificate("other.example", now() - DAY, now() + DAY), Serve::nothing);
        Client client(&config.tls);
        REQUIRE( client.connect(server.port()) == EBISU_SOCK_FAIL );
        CHECK( PORT(socket_get_protocol)(&client.tls) == nullptr );
        CHECK( PORT(socket_get_cipher)(&client.tls) == nullptr );
    }
}

namespace {

// The header of a record of this type and length, of TLS 1.2, without the
// record.
std::string record_header(unsigned char type, unsigned int length)
{
    const char header[] = { (char)type, 0x03, 0x03, (char)(length >> 8), (char)(length & 0xff) };
    return std::string(header, sizeof(header));
}

// The library's error, as logged: not mbedtls_strerror()'s misreading of a
// PSA code, which mbedTLS 4 returns for some of its own, and from it
// MBEDTLS_ERR_SSL_BAD_INPUT_DATA, -0x0087, as "UNKNOWN ERROR CODE (0080) :
// HMAC_DRBG - Read/write error in file", but PSA's name of it.
#ifndef EBISU_NO_LOG
void check_error_text(Captured& logger, long detail)
{
    CHECK_FALSE( logger.has("UNKNOWN ERROR CODE") );
    if (detail == -135) {
        CHECK( logger.has("-0x0087 PSA_ERROR_INVALID_ARGUMENT") );
    }
}
#endif

// Whether detail is the library's error for a record longer than it takes:
// from 2.28, mbedTLS says too that it has no room for so much input.
bool record_too_long(long detail)
{
#if defined(EBISU_TEST_TLS_MBEDTLS)
    return detail == TEST_ERR(SSL_INVALID_RECORD) || detail == TEST_ERR(SSL_BAD_INPUT_DATA);
#else
    return detail == TEST_ERR(SSL_INVALID_RECORD);
#endif
}

// A server that sends what is given as it is, at once if plain, after reading
// the ClientHello, or after the handshake, and then waits for the client to
// close.
ServerSpec send_then_wait(const std::string& data, bool plain)
{
    ServerSpec spec = serving(Serve::send_then_wait, data);
    spec.plain = plain;
    return spec;
}

} // namespace

// A server may send up to 16384 bytes of data in a record, which a build that
// takes fewer, as embedded ones are, refuses. 18432 bytes, the most a TLS 1.2
// record may hold, are more than any build takes.
TEST_CASE( "The " KIND " socket says when the server sends a record longer than it takes" ) {
    Config config;
    const std::string takes = " this " KIND " takes, as " IN_CONTENT_LEN_OPTION " sets it.";
    const std::string more_than = "more than the " + std::to_string(IN_CONTENT_LEN) + takes;

    SECTION("in the handshake") {
        TlsServer server(send_then_wait(record_header(22, 18432), true));
        Client client(&config.tls);
        REQUIRE( client.connect(server.port()) == EBISU_SOCK_FAIL );
        long detail = 0;
        CHECK( client.error(&detail) == EBISU_SOCK_ERROR_TLS );
        CAPTURE( detail );
        CHECK( record_too_long(detail) );
#ifdef EBISU_NO_LOG
        CHECK( client.logger.quiet() );
#else
        CHECK( client.logger.has("localhost sent a record of 18432 bytes, " + more_than) );
        check_error_text(client.logger, detail);
#endif
    }

    SECTION("once connected") {
        TlsServer server(send_then_wait(record_header(23, 18432), false));
        Client client(&config.tls);
        REQUIRE( client.connect(server.port()) == EBISU_SOCK_OK );
        ebisu_sock_code_t code = EBISU_SOCK_OK;
        client.recv(16, &code);
        CHECK( code == EBISU_SOCK_FAIL );
        long detail = 0;
        CHECK( client.error(&detail) == EBISU_SOCK_ERROR_TLS );
        CAPTURE( detail );
        CHECK( record_too_long(detail) );
#ifndef EBISU_NO_LOG
        CHECK( client.logger.has("the server sent a record of 18432 bytes, " + more_than) );
        check_error_text(client.logger, detail);
#endif
    }

    SECTION("but not of a server that isn't TLS") {
        // Whose "P/" would be a length of 20527.
        TlsServer server(send_then_wait("HTTP/1.1 400 Bad Request\r\nContent-Length: 0\r\n\r\n", true));
        Client client(&config.tls);
        REQUIRE( client.connect(server.port()) == EBISU_SOCK_FAIL );
        long detail = 0;
        CHECK( client.error(&detail) == EBISU_SOCK_ERROR_TLS );
        CHECK( detail == TEST_ERR(SSL_INVALID_RECORD) );
        CHECK_FALSE( client.logger.has("sent a record of") );
    }

    SECTION("nor of a record of a type TLS hasn't") {
        TlsServer server(send_then_wait(record_header(99, 18432), true));
        Client client(&config.tls);
        REQUIRE( client.connect(server.port()) == EBISU_SOCK_FAIL );
        CHECK_FALSE( client.logger.has("sent a record of") );
    }

    SECTION("nor of a record of a version TLS hasn't") {
        std::string header = record_header(22, 18432);
        header[1] = 9;
        TlsServer server(send_then_wait(header, true));
        Client client(&config.tls);
        REQUIRE( client.connect(server.port()) == EBISU_SOCK_FAIL );
        CHECK_FALSE( client.logger.has("sent a record of") );
    }

    SECTION("just over, which fails as for a MAC that doesn't match") {
        // As a record whose data is just over what the build takes does with
        // AES-CBC and no encrypt-then-MAC, in mbedTLS 2.4 and PolarSSL: here
        // a record of what it takes and 32 bytes, its data not what it says.
        const unsigned int length = IN_CONTENT_LEN + 32;
        TlsServer server(send_then_wait(record_header(23, length) + std::string(length, 'x'), false));
        Client client(&config.tls);
        REQUIRE( client.connect(server.port()) == EBISU_SOCK_OK );
        ebisu_sock_code_t code = EBISU_SOCK_OK;
        client.recv(16, &code);
        CHECK( code == EBISU_SOCK_FAIL );
        long detail = 0;
        CHECK( client.error(&detail) == EBISU_SOCK_ERROR_TLS );
        CHECK( detail == TEST_ERR(SSL_INVALID_MAC) );
#ifndef EBISU_NO_LOG
        CHECK( client.logger.has("the server sent a record of " + std::to_string(length) +
                " bytes, " + more_than) );
#endif
    }

    SECTION("but not of one no longer than it takes whose MAC doesn't match") {
        const unsigned int length = IN_CONTENT_LEN;
        TlsServer server(send_then_wait(record_header(23, length) + std::string(length, 'x'), false));
        Client client(&config.tls);
        REQUIRE( client.connect(server.port()) == EBISU_SOCK_OK );
        ebisu_sock_code_t code = EBISU_SOCK_OK;
        client.recv(16, &code);
        CHECK( code == EBISU_SOCK_FAIL );
        long detail = 0;
        CHECK( client.error(&detail) == EBISU_SOCK_ERROR_TLS );
        CHECK( detail == TEST_ERR(SSL_INVALID_MAC) );
        CHECK_FALSE( client.logger.has("sent a record of") );
    }

    SECTION("nor of a record no longer than it takes") {
        // Of a TLS version that isn't, which is refused whatever its length.
        std::string header = record_header(22, IN_CONTENT_LEN);
        header[2] = 9;
        TlsServer server(send_then_wait(header + std::string(IN_CONTENT_LEN, 'x'), true));
        Client client(&config.tls);
        REQUIRE( client.connect(server.port()) == EBISU_SOCK_FAIL );
        CHECK_FALSE( client.logger.has("sent a record of") );
    }
}

namespace {

// A server of no TLS at all that serves as said: say_nothing, saying nothing
// for as long as the client stays, or drip, the start of a handshake record of
// 16384 bytes, then a byte of it every 100 ms, each wait for the server short,
// and no end to them.
ServerSpec plain(Serve serve)
{
    ServerSpec spec = serving(serve);
    spec.plain = true;
    return spec;
}

double seconds_since(std::chrono::steady_clock::time_point start)
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

} // namespace

// The socket under it bounds each wait for the server, and not how many of
// them a handshake takes.
TEST_CASE( "The " KIND " socket gives up a handshake at the time set for it" ) {
    Config config;
    const char ran_out[] = "TLS handshake with localhost not done in the 1000 ms it has.";

    SECTION("with a server that says nothing, and no receive timeout") {
        TlsServer server(plain(Serve::say_nothing));
        Client client(&config.tls, 0, 0);
        PORT(socket_set_handshake_timeout)(&client.tls, test_system(), 1);
        auto start = std::chrono::steady_clock::now();
        CHECK( client.connect(server.port()) == EBISU_SOCK_FAIL );
        CHECK( seconds_since(start) >= 0.9 );
        CHECK( seconds_since(start) < 4 );
        CHECK( client.error() == EBISU_SOCK_ERROR_TIMEOUT );
#ifndef EBISU_NO_LOG
        CHECK( client.logger.has(ran_out) );
#endif
    }

    SECTION("with a server that sends a byte at a time") {
        TlsServer server(plain(Serve::drip));
        Client client(&config.tls, 5, 5);
        PORT(socket_set_handshake_timeout)(&client.tls, test_system(), 1);
        auto start = std::chrono::steady_clock::now();
        CHECK( client.connect(server.port()) == EBISU_SOCK_FAIL );
        CHECK( seconds_since(start) >= 0.9 );
        CHECK( seconds_since(start) < 4 );
        CHECK( client.error() == EBISU_SOCK_ERROR_TIMEOUT );
    }

    SECTION("over a socket without recv_wait, between its receives") {
        TlsServer server(plain(Serve::drip));
        TcpSocket tcp;
        tcp_socket_init(&tcp, 5, 5);
        ebisu_socket_ops_t ops = *tcp.base.ops;
        ops.recv_wait = nullptr;
        tcp.base.ops = &ops;
        PORT(socket_t) tls;
        PORT(socket_init)(&tls, &tcp.base, &config.tls);
        PORT(socket_set_handshake_timeout)(&tls, test_system(), 1);
        auto start = std::chrono::steady_clock::now();
        CHECK( tls.base.ops->connect(&tls.base, "localhost", server.port()) == EBISU_SOCK_FAIL );
        CHECK( seconds_since(start) >= 0.9 );
        CHECK( seconds_since(start) < 4 );
        long detail = 0;
        CHECK( tls.base.ops->last_error(&tls.base, &detail) == EBISU_SOCK_ERROR_TIMEOUT );
        tls.base.ops->close(&tls.base);
    }

    SECTION("and a handshake within it leaves the receive timeout as it was") {
        // "late", once the receive has timed out.
        TlsServer server(serving(Serve::write_when_released, "late"));
        Client client(&config.tls, 1);
        PORT(socket_set_handshake_timeout)(&client.tls, test_system(), 5);
        REQUIRE( client.connect(server.port()) == EBISU_SOCK_OK );
        auto start = std::chrono::steady_clock::now();
        ebisu_sock_code_t code;
        client.recv(64, &code);
        CHECK( code == EBISU_SOCK_FAIL );
        CHECK( client.error() == EBISU_SOCK_ERROR_TIMEOUT );
        CHECK( seconds_since(start) >= 0.9 );
        CHECK( seconds_since(start) < 4 );
        CHECK_FALSE( client.logger.has("not done in") );
        server.release();
        CHECK( client.recv(64) == "late" );
    }

    SECTION("unset, by the socket under it alone, as before") {
        TlsServer server(plain(Serve::say_nothing));
        Client client(&config.tls, 1, 1);
        auto start = std::chrono::steady_clock::now();
        CHECK( client.connect(server.port()) == EBISU_SOCK_FAIL );
        CHECK( seconds_since(start) >= 0.9 );
        CHECK( seconds_since(start) < 4 );
        CHECK( client.error() == EBISU_SOCK_ERROR_TIMEOUT );
        CHECK_FALSE( client.logger.has("not done in") );
    }

    SECTION("with no system, or one without a monotonic clock, or 0 seconds, there is none") {
        Client client(&config.tls);
        PORT(socket_set_handshake_timeout)(&client.tls, nullptr, 3);
        CHECK( client.tls._handshake_ms == 0 );
        ebisu_system_ops_t ops = *test_system()->ops;
        ops.monotonic_ms = nullptr;
        ebisu_system_t system = { &ops };
        PORT(socket_set_handshake_timeout)(&client.tls, &system, 3);
        CHECK( client.tls._handshake_ms == 0 );
        PORT(socket_set_handshake_timeout)(&client.tls, test_system(), 0);
        CHECK( client.tls._handshake_ms == 0 );
        PORT(socket_set_handshake_timeout)(&client.tls, test_system(), 3);
        CHECK( client.tls._handshake_ms == 3000 );
    }
}

namespace {

// The server name of the last ClientHello connect_to_host()'s server took, or
// "none" for a ClientHello without one, or "no handshake".
std::string sni_seen;

// What connecting to host gives, at a server whose certificate has alt_names
// for its subjectAltName, or none without any, and name for its commonName.
ebisu_sock_error_t connect_to_host(const char* host, const std::string& alt_names,
        ebisu_tls_verify_t verify = EBISU_TLS_VERIFY_FULL, const char* name = "other.invalid")
{
    Config config;
    REQUIRE( PORT(tls_set_verify)(&config.tls, verify, nullptr) );
    ebisu_sock_error_t error = EBISU_SOCK_ERROR_NONE;
    long detail = 0;
    {
        ServerSpec spec = serving(Serve::nothing);
        spec.certificate = Certificate(name, now() - DAY, now() + DAY, false,
                !alt_names.empty(), alt_names);
        spec.note_name = true;
        TlsServer server(spec);
        Client client(&config.tls);
        if (client.connect(server.port(), host) != EBISU_SOCK_OK) {
            error = client.error(&detail);
        }
        sni_seen = server.name_sent();
    }
    if (error == EBISU_SOCK_ERROR_VERIFY) {
        // Its name, and nothing else of it.
        CHECK( detail == TEST_BADCERT(CN_MISMATCH) );
    }
    return error;
}

}

// A certificate names the addresses it is issued for apart from the names:
// in subjectAltNames of a kind of their own, which PolarSSL, and mbedTLS but
// the later versions of mbedTLS 3, don't match a host against. And a
// ClientHello's server name is a name, never an address (RFC 6066, section 3).
TEST_CASE( "The " KIND " socket checks a host given as an address against the certificate's addresses" ) {
    SECTION("an IPv4 address the certificate is issued for, in any form a socket takes") {
        CHECK( connect_to_host("127.0.0.1", "IP:127.0.0.1") == EBISU_SOCK_ERROR_NONE );
        CHECK( sni_seen == "none" );
        CHECK( connect_to_host("127.1", "IP:127.0.0.1") == EBISU_SOCK_ERROR_NONE );
        CHECK( sni_seen == "none" );
        CHECK( connect_to_host("0x7f000001", "IP:127.0.0.1") == EBISU_SOCK_ERROR_NONE );
        CHECK( sni_seen == "none" );
    }
    SECTION("an IPv6 address the certificate is issued for") {
        // The server's, as IPv6 has an IPv4 address.
        CHECK( connect_to_host("::ffff:127.0.0.1", "IP:::ffff:127.0.0.1") == EBISU_SOCK_ERROR_NONE );
        CHECK( sni_seen == "none" );
        CHECK( connect_to_host("0:0:0:0:0:ffff:7f00:1", "IP:::ffff:127.0.0.1") == EBISU_SOCK_ERROR_NONE );
        CHECK( sni_seen == "none" );
    }
    SECTION("among other names and addresses, in a subjectAltName that is critical or not") {
        CHECK( connect_to_host("127.0.0.1", "DNS:other.invalid,IP:10.0.0.1,IP:::1,IP:127.0.0.1") ==
                EBISU_SOCK_ERROR_NONE );
        CHECK( connect_to_host("127.0.0.1", "critical,IP:10.0.0.1,IP:127.0.0.1") ==
                EBISU_SOCK_ERROR_NONE );
    }
    SECTION("an address the certificate isn't issued for") {
        CHECK( connect_to_host("127.0.0.1", "IP:127.0.0.2") == EBISU_SOCK_ERROR_VERIFY );
        CHECK( sni_seen == "none" );
        CHECK( connect_to_host("127.0.0.1", "IP:10.0.0.1,IP:127.0.0.2,DNS:localhost") ==
                EBISU_SOCK_ERROR_VERIFY );
        // IPv4's is none of IPv6's that has it, nor the other way round.
        CHECK( connect_to_host("127.0.0.1", "IP:::ffff:127.0.0.1") == EBISU_SOCK_ERROR_VERIFY );
        CHECK( connect_to_host("::ffff:127.0.0.1", "IP:127.0.0.1") == EBISU_SOCK_ERROR_VERIFY );
        // Nor of one that begins with its bytes.
        CHECK( connect_to_host("127.0.0.1", "IP:7f00:1::") == EBISU_SOCK_ERROR_VERIFY );
    }
    SECTION("an address the certificate has as a name, which is no address") {
        CHECK( connect_to_host("127.0.0.1", "DNS:127.0.0.1") == EBISU_SOCK_ERROR_VERIFY );
        CHECK( connect_to_host("127.0.0.1", "DNS:other.invalid", EBISU_TLS_VERIFY_FULL,
                    "127.0.0.1") == EBISU_SOCK_ERROR_VERIFY );
        // Nor is a name of the address's bytes.
        CHECK( connect_to_host("127.0.0.1", LOOPBACK_AS_NAME) == EBISU_SOCK_ERROR_VERIFY );
        // Without a subjectAltName at all.
        CHECK( connect_to_host("127.0.0.1", "", EBISU_TLS_VERIFY_FULL, "127.0.0.1") ==
                EBISU_SOCK_ERROR_VERIFY );
    }
    SECTION("no address, when the configuration checks the chain without the name") {
        CHECK( connect_to_host("127.0.0.1", "IP:127.0.0.2", EBISU_TLS_VERIFY_CHAIN) ==
                EBISU_SOCK_ERROR_NONE );
        CHECK( sni_seen == "none" );
    }
    SECTION("a name, with a socket that connected to an address before") {
        Config config;
        Client client(&config.tls);
        {
            TlsServer server(Certificate("other.invalid", now() - DAY, now() + DAY, false, true,
                        "IP:127.0.0.1"), Serve::nothing);
            REQUIRE( client.connect(server.port(), "127.0.0.1") == EBISU_SOCK_OK );
            CHECK( client.sock->ops->close(client.sock) == EBISU_SOCK_OK );
        }
        TlsServer server(Certificate(), Serve::nothing);
        CHECK( client.connect(server.port()) == EBISU_SOCK_OK );
    }
    SECTION("a name, as before: sent to the server, and checked against the names") {
        CHECK( connect_to_host("localhost", "DNS:localhost,IP:127.0.0.1") == EBISU_SOCK_ERROR_NONE );
        CHECK( sni_seen == "localhost" );
        CHECK( connect_to_host("localhost", "DNS:other.invalid,IP:127.0.0.1") ==
                EBISU_SOCK_ERROR_VERIFY );
        CHECK( sni_seen == "localhost" );
    }
}

#if defined(EBISU_TLS_RESUME)
namespace {

// A system whose monotonic_ms is the test's to move on.
struct Clocked {
    ebisu_system_t system;
    ebisu_system_ops_t ops;
    uint64_t now_ms;

    static uint64_t monotonic(ebisu_system_t* self) {
        return ((Clocked*)self)->now_ms;
    }

    Clocked() : now_ms(1000) {
        memset(&ops, 0, sizeof(ops));
        ops.monotonic_ms = monotonic;
        system.ops = &ops;
    }
};

// A connection, a round trip on it, and its close.
void round_trip(Client& client, uint16_t port)
{
    REQUIRE( client.connect(port) == EBISU_SOCK_OK );
    client.send("again");
    CHECK( client.recv(64) == "again" );
    CHECK( client.sock->ops->close(client.sock) == EBISU_SOCK_OK );
}

const int64_t MINUTE_MS = 60 * 1000;

}

// Every connection made a full handshake: the server's certificate chain and
// a key exchange, though khc makes a connection for each request. Built with
// EBISU_TLS_RESUME, a socket asked to keeps its last connection's session,
// for the next to the same host and port to resume.
TEST_CASE( "The " KIND " socket resumes the session of its last connection, when asked to" ) {
    Config config;
    Clocked clock;
    typedef std::vector<bool> resumed;

    SECTION("not unless asked") {
        TlsServer server(Certificate(), Serve::note_resumption, 2, Version::tls1_2);
        Client client(&config.tls);
        round_trip(client, server.port());
        round_trip(client, server.port());
        CHECK( server.resumptions() == resumed({ false, false }) );
    }

    SECTION("the next connections, once asked") {
        TlsServer server(Certificate(), Serve::note_resumption, 3, Version::tls1_2);
        Client client(&config.tls);
        PORT(socket_set_session_resume)(&client.tls, &clock.system);
        round_trip(client, server.port());
        round_trip(client, server.port());
        round_trip(client, server.port());
        CHECK( server.resumptions() == resumed({ false, true, true }) );
        CHECK( client.logger.quiet() );
    }

    SECTION("for an hour after the full handshake, however often resumed meanwhile") {
        TlsServer server(Certificate(), Serve::note_resumption, 4, Version::tls1_2);
        Client client(&config.tls);
        PORT(socket_set_session_resume)(&client.tls, &clock.system);
        round_trip(client, server.port());
        clock.now_ms += 59 * MINUTE_MS;
        round_trip(client, server.port());
        clock.now_ms += 2 * MINUTE_MS;
        round_trip(client, server.port());
        // The session of that full handshake.
        round_trip(client, server.port());
        CHECK( server.resumptions() == resumed({ false, true, false, true }) );
    }

    SECTION("only to the same host and port") {
        TlsServer server(Certificate(), Serve::note_resumption, 2, Version::tls1_2);
        // The same ticket keys, so that the other would resume a session of
        // the first's if it were offered one.
        TlsServer other(serving(Serve::note_resumption, "", Version::tls1_2), server);
        Client client(&config.tls);
        PORT(socket_set_session_resume)(&client.tls, &clock.system);
        round_trip(client, server.port());
        round_trip(client, other.port());
        round_trip(client, server.port());
        CHECK( server.resumptions() == resumed({ false, false }) );
        CHECK( other.resumptions() == resumed({ false }) );
    }

    SECTION("only while the configuration checks certificates as it did") {
        TlsServer server(Certificate(), Serve::note_resumption, 3, Version::tls1_2);
        Client client(&config.tls);
        PORT(socket_set_session_resume)(&client.tls, &clock.system);
        REQUIRE( PORT(tls_set_verify)(&config.tls, EBISU_TLS_VERIFY_NONE, nullptr) );
        round_trip(client, server.port());
        // A session of a connection that checked nothing, resumed, would
        // check nothing either.
        REQUIRE( PORT(tls_set_verify)(&config.tls, EBISU_TLS_VERIFY_FULL, nullptr) );
        round_trip(client, server.port());
        round_trip(client, server.port());
        CHECK( server.resumptions() == resumed({ false, false, true }) );
    }

    SECTION("none once told so, freeing the one kept") {
        TlsServer server(Certificate(), Serve::note_resumption, 2, Version::tls1_2);
        Client client(&config.tls);
        PORT(socket_set_session_resume)(&client.tls, &clock.system);
        round_trip(client, server.port());
        PORT(socket_set_session_resume)(&client.tls, nullptr);
        round_trip(client, server.port());
        CHECK( server.resumptions() == resumed({ false, false }) );
    }

    SECTION("with a server whose highest is TLS 1.3, none of that, whose tickets come after the handshake, or of TLS 1.2 where the library hasn't TLS 1.3") {
        TlsServer server(Certificate(), Serve::note_resumption, 2);
        Client client(&config.tls);
        PORT(socket_set_session_resume)(&client.tls, &clock.system);
        round_trip(client, server.port());
        round_trip(client, server.port());
#if TEST_TLS13
        CHECK( server.resumptions() == resumed({ false, false }) );
#else
        CHECK( server.resumptions() == resumed({ false, true }) );
#endif
    }
}
#endif

namespace {

// The port's socket from options, over the POSIX port's socket set up with
// the same options, as the platform's socket picked at build time has it.
struct OptionsClient {
    TcpSocket tcp;
    PORT(socket_t) tls;
    ebisu_socket_t* sock;

    OptionsClient(PORT(tls_t)* config, const ebisu_socket_options_t& options) {
        REQUIRE( tcp_socket_init_options(&tcp, &options) );
        REQUIRE( PORT(socket_init_options)(&tls, &tcp.base, config, &options) );
        sock = &tls.base;
    }

    ~OptionsClient() {
        sock->ops->close(sock);
#if defined(EBISU_TLS_RESUME)
        PORT(socket_set_session_resume)(&tls, nullptr);
#endif
    }

    ebisu_sock_code_t connect(uint16_t port, const char* host = "localhost") {
        return sock->ops->connect(sock, host, port);
    }

    ebisu_sock_error_t error(long* detail = nullptr) {
        long ignored = 0;
        return sock->ops->last_error(sock, detail != nullptr ? detail : &ignored);
    }
};

// The clients' socket options: their timeouts, and a logger.
ebisu_socket_options_t client_options(ebisu_logger_t* logger = nullptr)
{
    ebisu_socket_options_t options;
    ebisu_socket_options_init(&options);
    options.to_recv = 5;
    options.to_send = 5;
    options.logger = logger;
    return options;
}

// A configuration from options, with a random generator, where the library
// hasn't one of its own.
bool init_from(PORT(tls_t)* tls, const ebisu_tls_options_t& options, int* out_error = nullptr)
{
    bool done = PORT(tls_init_options)(tls, &options, out_error);
    if (done) {
        give_rng(tls);
    }
    return done;
}

// A file of the test's CA certificate: of a name of its own in /tmp, removed
// at the end, or, on ESP-IDF, in the firmware's directory for the tests'
// files, EBISU_TEST_FILES_DIR, written once and kept for the run, as each
// write and removal on its wear-levelled FAT partition takes seconds in QEMU.
struct CaFile {
    char path[64];
    CaFile() {
        const std::string& pem = ca_pem();
#if defined(ESP_PLATFORM)
        strcpy(path, EBISU_TEST_FILES_DIR "/ca.pem");
        static bool written = false;
        if (!written) {
            FILE* file = fopen(path, "w");
            REQUIRE( file != nullptr );
            written = fwrite(pem.data(), 1, pem.size(), file) == pem.size();
            REQUIRE( fclose(file) == 0 );
            REQUIRE( written );
        }
#else
        strcpy(path, "/tmp/ebisu_ca_XXXXXX");
        int fd = mkstemp(path);
        REQUIRE( fd >= 0 );
        REQUIRE( write(fd, pem.data(), pem.size()) == (ssize_t)pem.size() );
        close(fd);
#endif
    }
#if !defined(ESP_PLATFORM)
    ~CaFile() {
        remove(path);
    }
#endif
};

} // namespace

// Code that sets its configuration up from options names none of the port's
// calls.
TEST_CASE( "A " KIND " configuration from options takes its CA certificates, and checks as asked" ) {
    ebisu_tls_options_t options;
    memset(&options, 0xa5, sizeof(options));
    ebisu_tls_options_init(&options);
    const std::string& pem = ca_pem();
    CaFile file;
    Pin pin{};
    Certificate cert;
    ebisu_sock_error_t expected = EBISU_SOCK_ERROR_NONE;
    options.ca = (const unsigned char*)pem.c_str();
    options.ca_size = pem.size() + 1;

    SECTION("in memory") {
        cert = Certificate();
    }
    SECTION("in memory, refusing a certificate they didn't issue") {
        cert = own_certificate();
        expected = EBISU_SOCK_ERROR_VERIFY;
    }
#if defined(TEST_FS_IO)
    SECTION("from a file") {
        options.ca = nullptr;
        options.ca_size = 0;
        options.ca_file = file.path;
        cert = Certificate();
    }
#endif
    SECTION("the chain alone") {
        options.verify = EBISU_TLS_VERIFY_CHAIN;
        cert = Certificate("other.example", now() - DAY, now() + DAY);
    }
    SECTION("a pin, without CA certificates") {
        options.ca = nullptr;
        options.ca_size = 0;
        cert = own_certificate();
        pin = cert.pin();
        options.verify = EBISU_TLS_VERIFY_PIN;
        options.pin = pin.data();
    }
    SECTION("none, without CA certificates") {
        options.ca = nullptr;
        options.ca_size = 0;
        options.verify = EBISU_TLS_VERIFY_NONE;
        cert = own_certificate();
    }
    PORT(tls_t) tls;
    int error = -1;
    REQUIRE( init_from(&tls, options, &error) );
    CHECK( error == 0 );
    {
        TlsServer server(cert, Serve::nothing);
        OptionsClient client(&tls, client_options());
        if (expected == EBISU_SOCK_ERROR_NONE) {
            CHECK( client.connect(server.port()) == EBISU_SOCK_OK );
        } else {
            CHECK( client.connect(server.port()) == EBISU_SOCK_FAIL );
            CHECK( client.error() == expected );
        }
    }
    PORT(tls_free)(&tls);
}

TEST_CASE( "A " KIND " configuration refuses options it can't take" ) {
    Captured logger;
    ebisu_tls_options_t options;
    ebisu_tls_options_init(&options);
    options.logger = &logger.base;
    const std::string& pem = ca_pem();
    options.ca = (const unsigned char*)pem.c_str();
    options.ca_size = pem.size() + 1;
    CaFile file;
    std::string refused;
    PORT(tls_t) tls;
    int error = -1;

    SECTION("ca with ca_file") {
        options.ca_file = file.path;
        refused = "ca_file";
    }
#if !defined(TEST_FS_IO)
    SECTION("ca_file, without the library's files") {
        options.ca = nullptr;
        options.ca_file = file.path;
        refused = "ca_file";
    }
#endif
    SECTION("neither, which leaves the system's, which the library hasn't") {
        options.ca = nullptr;
        options.verify = GENERATE(EBISU_TLS_VERIFY_FULL, EBISU_TLS_VERIFY_CHAIN);
        refused = "ca";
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
    SECTION("resumption without a system to time it") {
        options.resumption = EBISU_TLS_RESUMPTION_ON;
        refused = "resumption";
    }
#if !defined(EBISU_TLS_RESUME)
    SECTION("resumption, in a build without it") {
        options.resumption = EBISU_TLS_RESUMPTION_ON;
        options.system = test_system();
        refused = "resumption";
    }
#endif
    SECTION("a handshake's time without a system to time it") {
        options.to_handshake = 10;
        refused = "to_handshake";
    }
    CHECK_FALSE( PORT(tls_init_options)(&tls, &options, &error) );
    CHECK( error == 0 );
#ifdef EBISU_NO_LOG
    CHECK( logger.lines.empty() );
#else
    CHECK( logger.lines.size() == 1 );
    CHECK( logger.has("the port can't take the option " + refused + ".") );
#endif
}

TEST_CASE( "A " KIND " configuration fails on CA certificates it can't read" ) {
    Captured logger;
    ebisu_tls_options_t options;
    ebisu_tls_options_init(&options);
    options.logger = &logger.base;
    std::string pem;
    PORT(tls_t) tls;
    int error = 0;

    SECTION("PEM it can't read") {
        pem = "-----BEGIN CERTIFICATE-----\nAAAA\n-----END CERTIFICATE-----\n";
        options.ca = (const unsigned char*)pem.c_str();
        options.ca_size = pem.size() + 1;
    }
#if defined(TEST_FS_IO)
    SECTION("a file that isn't there") {
        options.ca = nullptr;
        options.ca_file = "/nonexistent/ebisu_ca.pem";
    }
#endif
    CHECK_FALSE( PORT(tls_init_options)(&tls, &options, &error) );
    CHECK( error != 0 );
    CHECK( logger.lines.empty() );
}

namespace {

bool other_setup(const ebisu_socket_setup_info_t*, void*)
{
    return true;
}

// What a setup callback was given, each time, and what it answers at the TLS
// stage, with whether the socket under it had connected by then.
struct Setups {
    struct Call {
        ebisu_socket_stage_t stage;
        std::string host;
        uint16_t port;
        void* native;
        bool has_address;
        bool connected;
    };
    std::vector<Call> calls;
    bool tls_answer = true;
    const TcpSocket* tcp = nullptr;

    static bool setup(const ebisu_socket_setup_info_t* info, void* userdata) {
        Setups* setups = static_cast<Setups*>(userdata);
        Call call = {
            info->stage, info->host, info->port, info->native, info->address != nullptr,
            setups->tcp != nullptr && tcp_open(setups->tcp)
        };
        setups->calls.push_back(call);
        return info->stage == EBISU_SOCKET_STAGE_TCP || setups->tls_answer;
    }
};

} // namespace

// Code that sets its sockets up from options names none of the port's
// setters: the options and the configuration make the socket the setters
// would.
TEST_CASE( "The " KIND " socket takes its options whole" ) {
    Captured logger;
    ebisu_server_clock_t server_clock;
    REQUIRE( ebisu_server_clock_init(&server_clock, test_system()) );
    ebisu_tls_options_t tls_options;
    ebisu_tls_options_init(&tls_options);
    const std::string& pem = ca_pem();
    tls_options.ca = (const unsigned char*)pem.c_str();
    tls_options.ca_size = pem.size() + 1;
    ebisu_socket_options_t options;
    ebisu_socket_options_init(&options);
    TcpSocket tcp;
    tcp_socket_init(&tcp, 5, 5);
    int userdata = 0;
    PORT(tls_t) tls;
    PORT(socket_t) sock;
    memset(&sock, 0xa5, sizeof(sock));
    PORT(socket_t) set;

    SECTION("none, as the port's init call has them") {
        REQUIRE( PORT(tls_init_options)(&tls, &tls_options, nullptr) );
        REQUIRE( PORT(socket_init_options)(&sock, &tcp.base, &tls, &options) );
        PORT(socket_init)(&set, &tcp.base, &tls);
        CHECK( memcmp(&sock, &set, sizeof(sock)) == 0 );
    }
    SECTION("each, as its setter has it") {
        tls_options.clock = &server_clock.base;
        tls_options.system = test_system();
        tls_options.to_handshake = 9;
#if defined(EBISU_TLS_RESUME)
        tls_options.resumption = EBISU_TLS_RESUMPTION_ON;
        tls_options.session_lifetime = 7;
#endif
        REQUIRE( PORT(tls_init_options)(&tls, &tls_options, nullptr) );
        options.logger = &logger.base;
        options.setup = other_setup;
        options.setup_userdata = &userdata;
        // The socket under it's.
        options.to_recv = 3;
        options.nodelay = true;
        REQUIRE( PORT(socket_init_options)(&sock, &tcp.base, &tls, &options) );
        PORT(socket_init)(&set, &tcp.base, &tls);
        PORT(socket_set_logger)(&set, &logger.base);
        PORT(socket_set_setup)(&set, other_setup, &userdata);
        PORT(socket_set_clock)(&set, &server_clock.base);
        PORT(socket_set_handshake_timeout)(&set, test_system(), 9);
#if defined(EBISU_TLS_RESUME)
        PORT(socket_set_session_resume)(&set, test_system());
        PORT(socket_set_session_lifetime)(&set, 7);
#endif
        CHECK( memcmp(&sock, &set, sizeof(sock)) == 0 );
        CHECK( logger.lines.empty() );
    }
    PORT(tls_free)(&tls);
}

// For what the configuration doesn't have: the callback sets the TLS
// connection up before its handshake, once the socket under it has connected.
TEST_CASE( "The " KIND " socket's setup sets each connection up, or refuses it" ) {
    Config config;
    Captured logger;
    Setups setups;
    ebisu_socket_options_t options = client_options(&logger.base);
    options.setup = Setups::setup;
    options.setup_userdata = &setups;
    OptionsClient client(&config.tls, options);
    setups.tcp = &client.tcp;

    // The socket under it, for each of localhost's addresses it tries, then
    // the connection's context, once.
    SECTION("with the socket under it, and then the connection's context") {
        TlsServer server(Certificate(), Serve::nothing);
        REQUIRE( client.connect(server.port()) == EBISU_SOCK_OK );
        REQUIRE( setups.calls.size() >= 2 );
        const Setups::Call& tcp = setups.calls[setups.calls.size() - 2];
        const Setups::Call& tls_call = setups.calls.back();
        CHECK( tcp.stage == EBISU_SOCKET_STAGE_TCP );
        CHECK_FALSE( tcp.connected );
        CHECK( tls_call.stage == EBISU_SOCKET_STAGE_TLS );
        CHECK( tls_call.host == "localhost" );
        CHECK( tls_call.port == server.port() );
        CHECK( tls_call.native == &client.tls._ssl );
        CHECK_FALSE( tls_call.has_address );
        CHECK( tls_call.connected );
        CHECK( client.error() == EBISU_SOCK_ERROR_NONE );
        CHECK( logger.quiet() );
        client.sock->ops->close(client.sock);
    }
    SECTION("refused before the handshake, which closes the socket under it") {
        setups.tls_answer = false;
        TlsServer server(Certificate(), Serve::nothing);
        CHECK( client.connect(server.port()) == EBISU_SOCK_FAIL );
        REQUIRE( setups.calls.size() >= 2 );
        CHECK( setups.calls.back().stage == EBISU_SOCKET_STAGE_TLS );
        long detail = -1;
        CHECK( client.error(&detail) == EBISU_SOCK_ERROR_SETUP );
        CHECK( detail == 0 );
        CHECK_FALSE( tcp_open(&client.tcp) );
        CHECK( server.handshakes() == 0 );
#ifdef EBISU_NO_LOG
        CHECK( logger.lines.empty() );
#else
        CHECK( logger.has("the setup refused the connection to localhost.") );
#endif
    }
}

#if defined(EBISU_TLS_RESUME)
// A configuration from options has its sockets resume sessions for the
// lifetime it was given, by its system's monotonic_ms.
TEST_CASE( "The " KIND " socket resumes sessions as its configuration from options says" ) {
    Clocked clock;
    const std::string& pem = ca_pem();
    ebisu_tls_options_t tls_options;
    ebisu_tls_options_init(&tls_options);
    tls_options.ca = (const unsigned char*)pem.c_str();
    tls_options.ca_size = pem.size() + 1;
    tls_options.system = &clock.system;
    PORT(tls_t) tls;
    typedef std::vector<bool> resumed;
    std::vector<bool> expected;
    int64_t wait_ms = 0;

    SECTION("not by default") {
        expected = { false, false };
    }
    SECTION("not when off") {
        tls_options.resumption = EBISU_TLS_RESUMPTION_OFF;
        expected = { false, false };
    }
    SECTION("for an hour, on") {
        tls_options.resumption = EBISU_TLS_RESUMPTION_ON;
        wait_ms = 59 * MINUTE_MS;
        expected = { false, true };
    }
    SECTION("for the lifetime given") {
        tls_options.resumption = EBISU_TLS_RESUMPTION_ON;
        tls_options.session_lifetime = 60;
        wait_ms = 61 * 1000;
        expected = { false, false };
    }
    REQUIRE( init_from(&tls, tls_options) );
    {
        TlsServer server(Certificate(), Serve::note_resumption, 2, Version::tls1_2);
        OptionsClient client(&tls, client_options());
        for (int i = 0; i < 2; ++i) {
            REQUIRE( client.connect(server.port()) == EBISU_SOCK_OK );
            size_t sent = 0;
            REQUIRE( client.sock->ops->send(client.sock, "again", 5, &sent) == EBISU_SOCK_OK );
            char buffer[8];
            size_t received = 0;
            CHECK( client.sock->ops->recv(client.sock, buffer, sizeof(buffer), &received) ==
                    EBISU_SOCK_OK );
            CHECK( client.sock->ops->close(client.sock) == EBISU_SOCK_OK );
            clock.now_ms += wait_ms;
        }
        CHECK( server.resumptions() == resumed(expected) );
    }
    PORT(tls_free)(&tls);
}
#endif
