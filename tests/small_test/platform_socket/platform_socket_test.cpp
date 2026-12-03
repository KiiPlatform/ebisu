// platform's sockets of the ports this build picked, ebisu_platform_socket.h:
// set up from options as the ports' own init calls set them up, refused as
// the ports refuse, and saying what the ports take as the ports do. The TLS
// connections themselves are the ports' suites', and the broker's and the
// large tests', which go through these sockets.

#include "catch_amalgamated.hpp"
#include "test_callbacks.h"
#include "test_sockets.h"

#include <ebisu_platform_socket.h>

#if defined(EBISU_PLATFORM_TLS_OPENSSL)
#include <openssl/crypto.h>
#include <openssl/opensslv.h>
#elif defined(EBISU_PLATFORM_TLS_MBEDTLS)
#include <mbedtls/version.h>
#elif defined(EBISU_PLATFORM_TLS_POLARSSL)
#include <polarssl/version.h>
#endif

#include <stdio.h>
#include <string.h>

#include <string>

namespace {

using namespace test_sockets;

// The port's own init call for the TCP socket, to compare with.
bool port_tcp_init(ebisu_platform_tcp_socket_t* sock, const ebisu_socket_options_t* options)
{
#if defined(EBISU_PLATFORM_TCP_POSIX)
    return ebisu_posix_tcp_socket_init_options(sock, options);
#elif defined(EBISU_PLATFORM_TCP_WIN32)
    return ebisu_win32_tcp_socket_init_options(sock, options);
#elif defined(EBISU_PLATFORM_TCP_LWIP)
    return ebisu_lwip_tcp_socket_init_options(sock, options);
#else
    return ebisu_freertos_tcp_socket_init_options(sock, options);
#endif
}

ebisu_socket_options_t socket_options(ebisu_logger_t* logger = nullptr)
{
    ebisu_socket_options_t options;
    ebisu_socket_options_init(&options);
    options.to_recv = 5;
    options.to_send = 5;
    options.logger = logger;
    return options;
}

}

TEST_CASE( "The platform's TCP socket is the TCP port's, set up from options" ) {
    start_sockets();
    ebisu_socket_options_t options = socket_options();
    options.to_connect = 7;
    options.nodelay = true;
    ebisu_platform_tcp_socket_t sock;
    memset(&sock, 0xa5, sizeof(sock));
    ebisu_socket_t* socket = ebisu_platform_tcp_socket_init(&sock, &options);
    REQUIRE( socket == &sock.base );
    ebisu_platform_tcp_socket_t port;
    REQUIRE( port_tcp_init(&port, &options) );
    CHECK( memcmp(&sock, &port, sizeof(sock)) == 0 );

    SECTION("and connects") {
        uint16_t port_number = 0;
        socket_t listener = bound_socket(&port_number);
        REQUIRE( listener != no_socket );
        REQUIRE( socket->ops->connect(socket, "127.0.0.1", port_number) == EBISU_SOCK_OK );
        socket_t peer = accept_socket(listener);
        REQUIRE( peer != no_socket );
        size_t sent = 0;
        REQUIRE( socket->ops->send(socket, "ping", 4, &sent) == EBISU_SOCK_OK );
        char buffer[8];
        CHECK( recv_some(peer, buffer, sizeof(buffer)) == 4 );
        CHECK( std::string(buffer, 4) == "ping" );
        CHECK( socket->ops->close(socket) == EBISU_SOCK_OK );
        close_socket(peer);
        close_socket(listener);
    }
}

// What a portable application asks of EBISU_PLATFORM_TCP_KEEPALIVE: whether
// the TCP port takes keepalive's options, as it does.
TEST_CASE( "The platform's TCP socket takes keepalive as EBISU_PLATFORM_TCP_KEEPALIVE says" ) {
    test_callbacks::LoggerCtx logs;
    ebisu_socket_options_t options = socket_options(logs.get());
    options.keepalive_idle = 30;
    ebisu_platform_tcp_socket_t sock;
    CHECK( (ebisu_platform_tcp_socket_init(&sock, &options) != nullptr) ==
            (EBISU_PLATFORM_TCP_KEEPALIVE != 0) );
#if !EBISU_PLATFORM_TCP_KEEPALIVE && !defined(EBISU_NO_LOG)
    CHECK( logs.mentions("can't take the option keepalive_idle") );
#endif
}

#if !defined(EBISU_PLATFORM_TLS_NONE)

namespace {

// A file of a PEM certificate, which the configurations that take files read
// as they are set up: what is in it matters to none of these tests.
struct PemFile {
    std::string path;
    explicit PemFile(const std::string& pem) : path("ebisu_platform_socket_ca.pem") {
        FILE* f = fopen(path.c_str(), "wb");
        REQUIRE( f != nullptr );
        REQUIRE( fwrite(pem.data(), 1, pem.size(), f) == pem.size() );
        fclose(f);
    }
    ~PemFile() {
        remove(path.c_str());
    }
};

// A CA's certificate, self-signed, with RSA, which every TLS library reads,
// valid until 2126: what it is matters to none of these tests, which don't
// connect.
const char CA_PEM[] =
    "-----BEGIN CERTIFICATE-----\n"
    "MIIDLTCCAhWgAwIBAgIUARlpLbLt4XBsbB0w6zl9XIAIDjQwDQYJKoZIhvcNAQEL\n"
    "BQAwJTEjMCEGA1UEAwwaZWJpc3UgcGxhdGZvcm0gc29ja2V0IHRlc3QwIBcNMjYx\n"
    "MjAyMTEzNzIyWhgPMjEyNjExMDgxMTM3MjJaMCUxIzAhBgNVBAMMGmViaXN1IHBs\n"
    "YXRmb3JtIHNvY2tldCB0ZXN0MIIBIjANBgkqhkiG9w0BAQEFAAOCAQ8AMIIBCgKC\n"
    "AQEA2HTMAA9alH4xGkRDofyQ7IiUAbVzOpSewYYWL37bymW7SvbmJwxSF5jBzA9Y\n"
    "qGaYTD2hv+aFPHGM1zAX+F0/4NV5KBJeIbxkP7f0ZSNav7kF574x0004BjG6JhL2\n"
    "8WvCYwkmTw4t96xJOvRKLtkSzfueDchBKvrqAXRhkvXA0eMXpWW8nrRl+OqB9SEQ\n"
    "gDPUvQboaZEfdQvwhgkPckBvi6byZ04ikHnET+tx2IBN1LA3T2G45ZFtUgV2bATs\n"
    "letb/BpPt1bIOkTcDEgmYxPzYjPlcSy2OIiOIR/rC9yslU/TQ/6aRZnTc7ZhfCF8\n"
    "oWYmNssSY6PY2Gosq0nvVTKM1wIDAQABo1MwUTAdBgNVHQ4EFgQUvMLDtc2tCdeu\n"
    "cAey/f4+Z9RnOfAwHwYDVR0jBBgwFoAUvMLDtc2tCdeucAey/f4+Z9RnOfAwDwYD\n"
    "VR0TAQH/BAUwAwEB/zANBgkqhkiG9w0BAQsFAAOCAQEAVKP2DLUltrf1Rw4HawbP\n"
    "dUhbVHdToOhrcBqs2xKL0A9oZ8FBTEm3s3gWJWFj/Hz+mOZYFyY0Bfn7Bgd3QGOd\n"
    "B6JmECo9sN+H13ZizEuQyl4I0PE4ptdC9qi/m8SxHHGOiA1+kqcAjYsuhwKgmluR\n"
    "uDOkjfGJu7qdiC54etVsCqynP8QpBYVHs6A8P6XX+OYEQU8SLdiOf4RnFsaqDL8I\n"
    "Va/qswqOZ15aVcj1Ijfl/WPewxvMX6bgWpq7RsIrldyFUKwWCny46fVgChT4JDjt\n"
    "7SZc/fOpxhp/NTZYg8AIVRcx7r72WPM0FlEPyNR9DwzqLyXQcLg8E7BSnuzuadpK\n"
    "CQ==\n"
    "-----END CERTIFICATE-----\n";

}

TEST_CASE( "The platform's TLS socket is the TLS port's, set up from options" ) {
    ebisu_tls_options_t tls_options;
    ebisu_tls_options_init(&tls_options);
    tls_options.verify = EBISU_TLS_VERIFY_NONE;
    ebisu_platform_tls_t tls;
    long error = -1;
    REQUIRE( ebisu_platform_tls_init(&tls, &tls_options, &error) );
    CHECK( error == 0 );
    ebisu_socket_options_t options = socket_options();
    ebisu_platform_tls_socket_t sock;
    ebisu_socket_t* socket = ebisu_platform_tls_socket_init(&sock, &tls, &options);
    REQUIRE( socket == &sock.tls.base );
#if defined(EBISU_PLATFORM_TLS_MBEDTLS) || defined(EBISU_PLATFORM_TLS_POLARSSL)
    // Over the TCP port's socket, set up from the same options.
    ebisu_platform_tcp_socket_t tcp;
    REQUIRE( port_tcp_init(&tcp, &options) );
    CHECK( memcmp(&sock.tcp, &tcp, sizeof(tcp)) == 0 );
#endif
    CHECK( ebisu_platform_tls_socket_get_protocol(&sock) == nullptr );
    CHECK( ebisu_platform_tls_socket_get_cipher(&sock) == nullptr );
    ebisu_platform_tls_free(&tls);
}

// What a portable application asks of EBISU_PLATFORM_TLS_CA_SYSTEM and the
// rest: whether the TLS port takes each of these, as it does.
TEST_CASE( "The platform's TLS configuration takes what its macros say" ) {
    test_callbacks::LoggerCtx logs;
    ebisu_tls_options_t options;
    ebisu_tls_options_init(&options);
    options.logger = logs.get();
    PemFile file(CA_PEM);
    bool expected = false;
    const char* refused = nullptr;

    SECTION("the system's CA certificates") {
        expected = EBISU_PLATFORM_TLS_CA_SYSTEM != 0;
        refused = "ca";
    }
    SECTION("CA certificates in memory") {
        options.ca = (const unsigned char*)CA_PEM;
        options.ca_size = sizeof(CA_PEM);
        expected = EBISU_PLATFORM_TLS_CA_MEMORY != 0;
        refused = "ca";
    }
    SECTION("a file of CA certificates") {
        options.ca_file = file.path.c_str();
        expected = EBISU_PLATFORM_TLS_CA_FILE != 0;
        refused = "ca_file";
    }
    SECTION("resumption, with a system to time it") {
        options.verify = EBISU_TLS_VERIFY_NONE;
        options.resumption = EBISU_TLS_RESUMPTION_ON;
#if defined(EBISU_PLATFORM_TCP_POSIX)
        options.system = ebisu_posix_system();
#elif defined(EBISU_PLATFORM_TCP_WIN32)
        options.system = ebisu_win32_system();
#endif
        expected = EBISU_PLATFORM_TLS_RESUMPTION != 0;
        refused = "resumption";
    }
    ebisu_platform_tls_t tls;
    const bool taken = ebisu_platform_tls_init(&tls, &options, nullptr);
    CHECK( taken == expected );
    if (taken) {
        ebisu_platform_tls_free(&tls);
    }
#ifdef EBISU_NO_LOG
    (void)refused;
#else
    if (!expected) {
        CHECK( logs.mentions(std::string("can't take the option ") + refused) );
    }
#endif
}

TEST_CASE( "The platform's TLS socket refuses what its ports refuse" ) {
    test_callbacks::LoggerCtx logs;
    ebisu_tls_options_t options;
    ebisu_tls_options_init(&options);
    options.logger = logs.get();
    options.ca = (const unsigned char*)CA_PEM;
    options.ca_size = sizeof(CA_PEM);
    options.ca_file = "ca.pem";
    ebisu_platform_tls_t tls;
    long error = -1;
    CHECK_FALSE( ebisu_platform_tls_init(&tls, &options, &error) );
    CHECK( error == 0 );
#ifndef EBISU_NO_LOG
    CHECK( logs.lines.size() == 1 );
#endif
}

// What an application's --version prints, naming no TLS library: the TLS
// port's, as the library's headers say it and as the library says it.
TEST_CASE( "The platform's TLS library is the TLS port's, compiled and running" ) {
    const char* compiled = ebisu_platform_tls_library_compiled();
    const char* running = ebisu_platform_tls_library_running();
    REQUIRE( compiled != nullptr );
    REQUIRE( running != nullptr );
#if defined(EBISU_PLATFORM_TLS_OPENSSL)
    CHECK( std::string(compiled) == OPENSSL_VERSION_TEXT );
#if OPENSSL_VERSION_NUMBER >= 0x10100000L
    CHECK( std::string(running) == OpenSSL_version(OPENSSL_VERSION) );
#else
    CHECK( std::string(running) == SSLeay_version(SSLEAY_VERSION) );
#endif
#elif defined(EBISU_PLATFORM_TLS_SCHANNEL)
    CHECK( std::string(compiled) == "Schannel" );
    CHECK( std::string(running) == "Schannel" );
#elif defined(EBISU_PLATFORM_TLS_MBEDTLS)
    CHECK( std::string(compiled) == MBEDTLS_VERSION_STRING_FULL );
#if !defined(MBEDTLS_VERSION_C)
    CHECK( std::string(running) == MBEDTLS_VERSION_STRING_FULL );
#elif MBEDTLS_VERSION_MAJOR >= 4
    CHECK( std::string(running) == mbedtls_version_get_string_full() );
#else
    char library[18];
    mbedtls_version_get_string_full(library);
    CHECK( std::string(running) == library );
#endif
#else
    CHECK( std::string(compiled) == POLARSSL_VERSION_STRING_FULL );
#if !defined(POLARSSL_VERSION_C)
    CHECK( std::string(running) == POLARSSL_VERSION_STRING_FULL );
#else
    char library[18];
    version_get_string_full(library);
    CHECK( std::string(running) == library );
#endif
#endif
    // Strings that last: the same at each call.
    CHECK( ebisu_platform_tls_library_compiled() == compiled );
    CHECK( ebisu_platform_tls_library_running() == running );
}

#endif
