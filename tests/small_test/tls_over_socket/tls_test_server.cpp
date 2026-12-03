// tls_test_server.h's servers, in this process, with OpenSSL and POSIX's
// sockets, and their certificates, issued by a CA of the test's own. A
// failure to make one throws std::runtime_error, which a test case reports.
#include "tls_test_server.h"

#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/ssl.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cstring>
#include <ctime>
#include <functional>
#include <mutex>
#include <stdexcept>
#include <thread>

namespace tls_test {

const char LOOPBACK_AS_NAME[] = "a dNSName of 127.0.0.1's bytes";

namespace {

void must(bool ok, const char* what)
{
    if (!ok) {
        throw std::runtime_error(std::string("TLS test server: ") + what);
    }
}

// EC P-256, quick to make, under valgrind too.
EVP_PKEY* make_key()
{
    EVP_PKEY* key = nullptr;
    EVP_PKEY_CTX* ctx = EVP_PKEY_CTX_new_id(EVP_PKEY_EC, nullptr);
    must(EVP_PKEY_keygen_init(ctx) == 1, "EVP_PKEY_keygen_init");
    must(EVP_PKEY_CTX_set_ec_paramgen_curve_nid(ctx, NID_X9_62_prime256v1) == 1,
            "EVP_PKEY_CTX_set_ec_paramgen_curve_nid");
    must(EVP_PKEY_keygen(ctx, &key) == 1, "EVP_PKEY_keygen");
    EVP_PKEY_CTX_free(ctx);
    return key;
}

void add_extension(X509* cert, X509V3_CTX* ctx, int nid, const std::string& value)
{
    X509_EXTENSION* extension = X509V3_EXT_conf_nid(nullptr, ctx, nid,
            const_cast<char*>(value.c_str()));
    must(extension != nullptr, "X509V3_EXT_conf_nid");
    must(X509_add_ext(cert, extension, -1) == 1, "X509_add_ext");
    X509_EXTENSION_free(extension);
}

// A certificate for name, valid from not_before to not_after, issued by the
// issuer with its key, or self-signed without one: a CA's, or a server's.
X509* issue(EVP_PKEY* key, const std::string& name, bool ca, time_t not_before,
        time_t not_after, X509* issuer = nullptr, EVP_PKEY* issuer_key = nullptr,
        bool alt_name = true, const std::string& alt_names = "")
{
    static long serial = 1;
    X509* cert = X509_new();
    must(X509_set_version(cert, 2) == 1, "X509_set_version");
    ASN1_INTEGER_set(X509_get_serialNumber(cert), serial++);
    must(ASN1_TIME_set(X509_get_notBefore(cert), not_before) != nullptr, "notBefore");
    must(ASN1_TIME_set(X509_get_notAfter(cert), not_after) != nullptr, "notAfter");
    must(X509_set_pubkey(cert, key) == 1, "X509_set_pubkey");
    // A name of its own, which X509_set_subject_name() copies: OpenSSL 4
    // gives the certificate's as const.
    X509_NAME* subject = X509_NAME_new();
    must(X509_NAME_add_entry_by_txt(subject, "CN", MBSTRING_ASC,
            (const unsigned char*)name.c_str(), -1, -1, 0) == 1, "CN");
    must(X509_set_subject_name(cert, subject) == 1, "X509_set_subject_name");
    must(X509_set_issuer_name(cert,
                issuer != nullptr ? X509_get_subject_name(issuer) : subject) == 1,
            "X509_set_issuer_name");
    X509_NAME_free(subject);
    X509V3_CTX ctx;
    X509V3_set_ctx_nodb(&ctx);
    X509V3_set_ctx(&ctx, issuer != nullptr ? issuer : cert, cert, nullptr, nullptr, 0);
    if (ca) {
        add_extension(cert, &ctx, NID_basic_constraints, "critical,CA:TRUE");
        add_extension(cert, &ctx, NID_key_usage, "critical,keyCertSign,cRLSign");
    } else {
        add_extension(cert, &ctx, NID_basic_constraints, "CA:FALSE");
        if (alt_name && alt_names == LOOPBACK_AS_NAME) {
            // What no configuration string says: a dNSName of an address's
            // bytes.
            static const unsigned char loopback[] = { 127, 0, 0, 1 };
            GENERAL_NAMES* names = sk_GENERAL_NAME_new_null();
            GENERAL_NAME* entry = GENERAL_NAME_new();
            ASN1_IA5STRING* value = ASN1_IA5STRING_new();
            must(ASN1_STRING_set(value, loopback, sizeof(loopback)) == 1, "ASN1_STRING_set");
            GENERAL_NAME_set0_value(entry, GEN_DNS, value);
            sk_GENERAL_NAME_push(names, entry);
            must(X509_add1_ext_i2d(cert, NID_subject_alt_name, names, 0, 0) == 1,
                    "X509_add1_ext_i2d");
            sk_GENERAL_NAME_pop_free(names, GENERAL_NAME_free);
        } else if (alt_name) {
            add_extension(cert, &ctx, NID_subject_alt_name,
                    alt_names.empty() ? "DNS:" + name : alt_names);
        }
        add_extension(cert, &ctx, NID_ext_key_usage, "serverAuth");
    }
    must(X509_sign(cert, issuer_key != nullptr ? issuer_key : key, EVP_sha256()) > 0,
            "X509_sign");
    return cert;
}

// The test's CA, valid from a year ago for ten years, and the key of the
// servers' certificates, which it issues.
struct Pki {
    EVP_PKEY* ca_key;
    X509* ca;
    EVP_PKEY* key;
    time_t now;
    std::string ca_pem;

    Pki() : now(time(nullptr)) {
        ca_key = make_key();
        ca = issue(ca_key, "ebisu test CA", true, now - 365 * DAY, now + 3650 * DAY);
        key = make_key();
        BIO* bio = BIO_new(BIO_s_mem());
        must(PEM_write_bio_X509(bio, ca) == 1, "PEM_write_bio_X509");
        char* data = nullptr;
        long length = BIO_get_mem_data(bio, &data);
        ca_pem.assign(data, (size_t)length);
        BIO_free(bio);
    }
};

Pki& pki()
{
    static Pki instance;
    return instance;
}

int openssl_version(Version version)
{
    switch (version) {
        case Version::tls1_0: return TLS1_VERSION;
        case Version::tls1_1: return TLS1_1_VERSION;
        case Version::tls1_2: return TLS1_2_VERSION;
        default: return 0;
    }
}

// Waits up to 10 seconds for the flag, so that a server whose test failed
// before setting it still ends.
bool wait_for(const std::atomic<bool>& flag)
{
    for (int i = 0; i < 1000 && !flag; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return flag;
}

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

void read_until_closed(int fd)
{
    char buffer[2048];
    while (read(fd, buffer, sizeof(buffer)) > 0) {
    }
}

} // namespace

int64_t now()
{
    return (int64_t)pki().now;
}

const std::string& ca_pem()
{
    return pki().ca_pem;
}

struct Certificate::Impl {
    X509* cert;
    ~Impl() {
        X509_free(cert);
    }
};

Certificate::Certificate()
    : Certificate("localhost", now() - DAY, now() + DAY)
{
}

Certificate::Certificate(const std::string& name, int64_t not_before, int64_t not_after,
        bool self_signed)
    : Certificate(name, not_before, not_after, self_signed, true, "")
{
}

Certificate::Certificate(const std::string& name, int64_t not_before, int64_t not_after,
        bool self_signed, bool alt_name, const std::string& alt_names)
    : impl(std::make_shared<Impl>())
{
    impl->cert = self_signed ?
        issue(pki().key, name, false, (time_t)not_before, (time_t)not_after, nullptr, nullptr,
                alt_name, alt_names) :
        issue(pki().key, name, false, (time_t)not_before, (time_t)not_after, pki().ca,
                pki().ca_key, alt_name, alt_names);
}

Pin Certificate::pin() const
{
    Pin pin;
    unsigned int len = 0;
    must(X509_digest(impl->cert, EVP_sha256(), pin.data(), &len) == 1 && len == pin.size(),
            "X509_digest");
    return pin;
}

Pin Certificate::public_key_pin() const
{
    EVP_PKEY* key = X509_get_pubkey(impl->cert);
    unsigned char* der = nullptr;
    int der_len = i2d_PUBKEY(key, &der);
    must(der_len > 0, "i2d_PUBKEY");
    Pin pin;
    unsigned int len = 0;
    must(EVP_Digest(der, (size_t)der_len, pin.data(), &len, EVP_sha256(), nullptr) == 1 &&
            len == pin.size(), "EVP_Digest");
    OPENSSL_free(der);
    EVP_PKEY_free(key);
    return pin;
}

struct TlsServer::Impl {
    ServerSpec spec;
    SSL_CTX* ctx = nullptr;
    int listener = -1;
    uint16_t port = 0;
    std::thread accepting;
    std::mutex lock;
    std::vector<std::thread> serving;
    std::atomic<int> handshakes{0};
    std::atomic<bool> released{false};
    std::atomic<bool> progressed{false};
    std::atomic<bool> went{false};
    std::string name_sent = "no handshake";
    std::vector<bool> resumptions;

    static int note_name(SSL* ssl, int*, void* arg) {
        Impl* impl = static_cast<Impl*>(arg);
        const char* name = SSL_get_servername(ssl, TLSEXT_NAMETYPE_host_name);
        std::lock_guard<std::mutex> guard(impl->lock);
        impl->name_sent = name != nullptr ? name : "none";
        return SSL_TLSEXT_ERR_OK;
    }

    void progress(bool ok) {
        went = ok;
        progressed = true;
    }

    // What the spec says to do with a connection: ssl is null if plain.
    void serve(SSL* ssl, int fd) {
        char buffer[2048];
        switch (spec.serve) {
            case Serve::echo:
            case Serve::note_resumption: {
                if (spec.serve == Serve::note_resumption) {
                    std::lock_guard<std::mutex> guard(lock);
                    resumptions.push_back(SSL_session_reused(ssl) == 1);
                }
                int n = SSL_read(ssl, buffer, 256);
                if (n > 0) {
                    SSL_write(ssl, buffer, n);
                }
                // For the client to close first.
                SSL_read(ssl, buffer, 256);
                break;
            }
            case Serve::nothing:
                break;
            case Serve::write_when_released:
            case Serve::write:
                if (spec.serve == Serve::write_when_released) {
                    wait_for(released);
                }
                SSL_write(ssl, spec.payload.data(), (int)spec.payload.size());
                SSL_read(ssl, buffer, 16);
                break;
            case Serve::hello_request:
            case Serve::hello_request_then_wait:
                progress(SSL_renegotiate(ssl) == 1 && SSL_do_handshake(ssl) == 1);
                if (spec.serve == Serve::hello_request_then_wait) {
                    wait_for(released);
                }
                SSL_write(ssl, "ok", 2);
                SSL_read(ssl, buffer, 16);
                break;
            case Serve::bad_record_when_released: {
                wait_for(released);
                // Application data that doesn't decrypt.
                unsigned char record[5 + 32] = { 0x17, 0x03, 0x03, 0x00, 0x20 };
                for (int i = 0; i < 32; ++i) {
                    record[5 + i] = (unsigned char)(i + 1);
                }
                (void)!write(fd, record, sizeof(record));
                SSL_read(ssl, buffer, 16);
                break;
            }
            case Serve::reset_when_released: {
                wait_for(released);
                // Closed with a reset rather than a FIN.
                linger reset = { 1, 0 };
                progress(setsockopt(fd, SOL_SOCKET, SO_LINGER, &reset, sizeof(reset)) == 0);
                break;
            }
            case Serve::http_400: {
                (void)recv(fd, buffer, 512, 0);
                const char response[] = "HTTP/1.1 400 Bad Request\r\nContent-Length: 0\r\n\r\n";
                (void)send(fd, response, sizeof(response) - 1, 0);
                break;
            }
            case Serve::alert: {
                (void)recv(fd, buffer, sizeof(buffer), 0);
                const unsigned char record[] = {
                    0x15, 0x03, 0x03, 0x00, 0x02, 0x02, (unsigned char)spec.alert };
                (void)send(fd, record, sizeof(record), 0);
                (void)recv(fd, buffer, sizeof(buffer), 0);
                break;
            }
            case Serve::tls10_hello:
                (void)recv(fd, buffer, sizeof(buffer), 0);
                (void)send(fd, TLS10_SERVER_HELLO, sizeof(TLS10_SERVER_HELLO), 0);
                // For the client to close first.
                (void)recv(fd, buffer, sizeof(buffer), 0);
                break;
            case Serve::send_then_wait:
                if (spec.plain) {
                    (void)!read(fd, buffer, sizeof(buffer));
                }
                (void)!write(fd, spec.payload.data(), spec.payload.size());
                read_until_closed(fd);
                break;
            case Serve::say_nothing:
                read_until_closed(fd);
                break;
            case Serve::drip: {
                const char header[] = { 0x16, 0x03, 0x03, 0x40, 0x00 };
                (void)!write(fd, header, sizeof(header));
                for (int i = 0; i < 100; ++i) {
                    const char byte = 0x02;
                    if (send(fd, &byte, 1, MSG_NOSIGNAL) != 1) {
                        break;
                    }
                    std::this_thread::sleep_for(std::chrono::milliseconds(100));
                }
                break;
            }
        }
    }

    Impl(const ServerSpec& s, SSL_CTX* tickets_of) : spec(s) {
        // A write to a client that has gone.
        signal(SIGPIPE, SIG_IGN);
        ctx = SSL_CTX_new(TLS_server_method());
        must(ctx != nullptr, "SSL_CTX_new");
        must(SSL_CTX_use_certificate(ctx, spec.certificate.impl->cert) == 1,
                "SSL_CTX_use_certificate");
        must(SSL_CTX_use_PrivateKey(ctx, pki().key) == 1, "SSL_CTX_use_PrivateKey");
        if (spec.min_version != Version::any) {
            must(SSL_CTX_set_min_proto_version(ctx, openssl_version(spec.min_version)) == 1,
                    "SSL_CTX_set_min_proto_version");
        }
        if (spec.max_version != Version::any) {
            must(SSL_CTX_set_max_proto_version(ctx, openssl_version(spec.max_version)) == 1,
                    "SSL_CTX_set_max_proto_version");
        }
        if (!spec.ciphers.empty()) {
            must(SSL_CTX_set_cipher_list(ctx, spec.ciphers.c_str()) == 1,
                    "SSL_CTX_set_cipher_list");
        }
        if (spec.server_preference) {
            SSL_CTX_set_options(ctx, SSL_OP_CIPHER_SERVER_PREFERENCE);
        }
        if (spec.note_name) {
            SSL_CTX_set_tlsext_servername_callback(ctx, note_name);
            SSL_CTX_set_tlsext_servername_arg(ctx, this);
        }
        if (tickets_of != nullptr) {
            unsigned char keys[80];
            must(SSL_CTX_get_tlsext_ticket_keys(tickets_of, keys, sizeof(keys)) == 1,
                    "SSL_CTX_get_tlsext_ticket_keys");
            must(SSL_CTX_set_tlsext_ticket_keys(ctx, keys, sizeof(keys)) == 1,
                    "SSL_CTX_set_tlsext_ticket_keys");
        }
        listener = socket(AF_INET, SOCK_STREAM, 0);
        must(listener >= 0, "socket");
        sockaddr_in addr;
        memset(&addr, 0, sizeof(addr));
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        must(bind(listener, (sockaddr*)&addr, sizeof(addr)) == 0, "bind");
        socklen_t length = sizeof(addr);
        must(getsockname(listener, (sockaddr*)&addr, &length) == 0, "getsockname");
        port = ntohs(addr.sin_port);
        must(listen(listener, 16) == 0, "listen");
        accepting = std::thread([this] {
            for (int i = 0; i < spec.connections; ++i) {
                pollfd pfd = { listener, POLLIN, 0 };
                if (poll(&pfd, 1, 10000) != 1) {
                    return;
                }
                int fd = accept(listener, nullptr, nullptr);
                if (fd < 0) {
                    return;
                }
                std::lock_guard<std::mutex> guard(lock);
                serving.emplace_back([this, fd] {
                    if (spec.plain) {
                        serve(nullptr, fd);
                    } else {
                        SSL* ssl = SSL_new(ctx);
                        SSL_set_fd(ssl, fd);
                        if (SSL_accept(ssl) == 1) {
                            ++handshakes;
                            serve(ssl, fd);
                        }
                        SSL_free(ssl);
                    }
                    close(fd);
                });
            }
        });
    }

    ~Impl() {
        accepting.join();
        for (std::thread& thread : serving) {
            thread.join();
        }
        close(listener);
        SSL_CTX_free(ctx);
    }
};

TlsServer::TlsServer(const ServerSpec& spec)
    : impl(new Impl(spec, nullptr))
{
}

TlsServer::TlsServer(const Certificate& certificate, Serve serve, int connections,
        Version max_version)
{
    ServerSpec spec;
    spec.certificate = certificate;
    spec.serve = serve;
    spec.connections = connections;
    spec.max_version = max_version;
    impl.reset(new Impl(spec, nullptr));
}

TlsServer::TlsServer(const ServerSpec& spec, const TlsServer& other)
    : impl(new Impl(spec, other.impl->ctx))
{
}

TlsServer::~TlsServer() = default;

uint16_t TlsServer::port() const
{
    return impl->port;
}

int TlsServer::handshakes() const
{
    return impl->handshakes;
}

void TlsServer::release()
{
    impl->released = true;
}

bool TlsServer::progress(bool* went)
{
    if (!wait_for(impl->progressed)) {
        return false;
    }
    *went = impl->went;
    return true;
}

std::string TlsServer::name_sent() const
{
    std::lock_guard<std::mutex> guard(impl->lock);
    return impl->name_sent;
}

std::vector<bool> TlsServer::resumptions() const
{
    std::lock_guard<std::mutex> guard(impl->lock);
    return impl->resumptions;
}

} // namespace tls_test
