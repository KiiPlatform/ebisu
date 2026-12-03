// The TLS servers tls_over_socket_test.cpp connects its sockets to, and their
// certificates, described rather than written: what each does is one of the
// ways below, so that they can be made anywhere OpenSSL is, in the test's own
// process, as tls_test_server.cpp makes them, or in a program of their own on
// another machine, for a test that runs where OpenSSL isn't, as
// tls_test_remote.cpp asks tls_test_helper.cpp for them.
//
// Every server listens on its machine's loopback, at a port of its own, and
// presents a certificate of the servers' one key, issued by the test's CA, or
// self-signed, as described. It serves each connection on a thread of its
// own, once the handshake is done, or without TLS at all if plain, and waits
// 10 seconds at the most for each connection it is told to take.
#ifndef EBISU_TLS_TEST_SERVER_H
#define EBISU_TLS_TEST_SERVER_H

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace tls_test {

const int64_t DAY = 24 * 60 * 60;

// The time the test's CA, and so its certificates, take for now, in seconds
// since the epoch: the clocks the tests give the sockets are set from it.
int64_t now();

// The CA's certificate, PEM.
const std::string& ca_pem();

// The host this process reaches the servers at, in place of the one a test
// connects to, for which TLS still checks the certificate: null where they
// are this process's own, on its loopback.
const char* servers_host();

// For a certificate's alt_names: a subjectAltName with one name, a dNSName,
// of the 4 bytes 127.0.0.1 is as an address, which no configuration string
// says.
const char LOOPBACK_AS_NAME[] = "a dNSName of 127.0.0.1's bytes";

// A SHA-256, as a pin is.
typedef std::array<unsigned char, 32> Pin;

// A certificate for name, valid from not_before to not_after, issued by the
// test's CA, or self-signed, with a subjectAltName of alt_names, OpenSSL's
// configuration string of them such as "DNS:a,IP:127.0.0.1", which may start
// with "critical,", or DNS:name if empty, or none without alt_name. It may be
// given to more than one server.
class Certificate {
public:
    // localhost's, issued by the CA, valid from a day ago to a day from now.
    Certificate();
    Certificate(const std::string& name, int64_t not_before, int64_t not_after,
            bool self_signed = false);
    Certificate(const std::string& name, int64_t not_before, int64_t not_after,
            bool self_signed, bool alt_name, const std::string& alt_names);

    // Its pin, and its public key's, as EBISU_TLS_VERIFY_PIN takes them.
    Pin pin() const;
    Pin public_key_pin() const;

    // What the implementation knows it by.
    struct Impl;
    std::shared_ptr<Impl> impl;
};

// What a server does with each connection.
enum class Serve {
    // Reads up to 256 bytes, sends them back, and reads again, until the
    // client closes.
    echo,
    // Nothing: the connection ends once the handshake does.
    nothing,
    // Waits for release(), sends the payload, and reads until the client
    // closes.
    write_when_released,
    // Sends the payload, and reads until the client closes.
    write,
    // Asks for a renegotiation, with a HelloRequest, then sends "ok", and
    // reads until the client closes: progress() says the request went, and
    // whether it did. With TLS 1.2 at the most, which has renegotiation.
    hello_request,
    // As hello_request, but waits for release() before sending "ok".
    hello_request_then_wait,
    // Waits for release(), then sends, outside the TLS session, a record of
    // application data of 32 bytes that doesn't decrypt, and reads until the
    // client closes.
    bad_record_when_released,
    // Waits for release(), then closes the connection with a reset, a linger
    // of 0: progress() says it got there, and whether the linger was set.
    reset_when_released,
    // Plain: reads the client's hello, answers with an HTTP 400, and closes.
    http_400,
    // Plain: reads the client's hello, answers with a fatal TLS 1.2 alert of
    // the given description, and reads until the client closes.
    alert,
    // Plain: reads the client's hello, answers with a TLS 1.0 ServerHello,
    // and reads until the client closes.
    tls10_hello,
    // Sends the payload as it is, outside any TLS session: plain, once it has
    // read the client's hello, or after the handshake; then reads until the
    // client closes.
    send_then_wait,
    // Plain: reads until the client closes, saying nothing.
    say_nothing,
    // Plain: sends a handshake record's header for 16384 bytes, then a byte
    // every 100 ms, up to 100 of them, until the client goes.
    drip,
    // Notes whether the connection resumed a session, then as echo.
    note_resumption,
};

// The highest or lowest TLS version a server takes.
enum class Version { any, tls1_0, tls1_1, tls1_2 };

// A server, as TlsServer takes it.
struct ServerSpec {
    Certificate certificate;
    Serve serve = Serve::echo;
    // What write_when_released, write and send_then_wait send.
    std::string payload;
    // alert's description.
    int alert = 0;
    // How many connections it takes, one after the other or at once.
    int connections = 1;
    Version min_version = Version::any;
    Version max_version = Version::any;
    // Its cipher suites, OpenSSL's cipher list, or its defaults if empty.
    std::string ciphers;
    // Whether its order of the suites wins over the client's.
    bool server_preference = false;
    // Without TLS at all: the serve is given the connection as it is.
    bool plain = false;
    // Whether it notes the name the client sends in the handshake, SNI.
    bool note_name = false;
};

class TlsServer {
public:
    explicit TlsServer(const ServerSpec& spec);
    TlsServer(const Certificate& certificate, Serve serve, int connections = 1,
            Version max_version = Version::any);
    // With the session ticket keys of other, so that a ticket of one is one
    // of the other's.
    TlsServer(const ServerSpec& spec, const TlsServer& other);
    // Takes the connections it was told to, or gives up waiting for them,
    // and waits for each to be served.
    ~TlsServer();

    uint16_t port() const;
    // Handshakes done so far.
    int handshakes() const;
    // What a serve that waits for it waits for.
    void release();
    // Waits 10 seconds at the most for a serve that says how it went to have
    // done so: false if it hasn't; otherwise how it went, in *went.
    bool progress(bool* went);
    // The name the last handshake's client sent, "none" for none, or "no
    // handshake" before any, with note_name.
    std::string name_sent() const;
    // Whether each connection resumed a session, in their order, with
    // note_resumption.
    std::vector<bool> resumptions() const;

    struct Impl;
private:
    std::unique_ptr<Impl> impl;
};

} // namespace tls_test

#endif /* EBISU_TLS_TEST_SERVER_H */
