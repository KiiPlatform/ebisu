// tls_test_server.h's servers and certificates, made by tls_test_helper.cpp
// on another machine, which the test asks for them over a connection to it,
// in the calls tls_test_wire.h has, for a test that runs where OpenSSL isn't,
// as on an ESP32 in QEMU. The helper is at the address EBISU_TEST_HELPER
// gives in the environment, "<IPv4 address>:<port>", as
// tests/esp32/run_test.py gives it a firmware, and its servers at the same
// address, which servers_host() gives. A call that fails throws
// std::runtime_error, as a server that tls_test_server.cpp fails to make
// does.
#include "tls_test_server.h"
#include "tls_test_wire.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <stdexcept>
#include <string>
#include <vector>

namespace tls_test {

namespace {

std::runtime_error failure(const std::string& what)
{
    return std::runtime_error("TLS test helper: " + what);
}

long long number(const std::string& word)
{
    char* end = nullptr;
    long long value = std::strtoll(word.c_str(), &end, 10);
    if (word.empty() || *end != '\0') {
        throw failure("not a number: " + word);
    }
    return value;
}

std::string text(const std::string& word)
{
    std::string data;
    if (!wire::unhex(word, &data)) {
        throw failure("not hex: " + word);
    }
    return data;
}

// The connection to the helper, made when first called for, and its calls,
// one at a time.
class Helper {
public:
    Helper() {
        const char* given = std::getenv("EBISU_TEST_HELPER");
        if (given == nullptr) {
            throw failure("EBISU_TEST_HELPER isn't set");
        }
        std::string address(given);
        size_t colon = address.rfind(':');
        sockaddr_in addr;
        std::memset(&addr, 0, sizeof(addr));
        addr.sin_family = AF_INET;
        if (colon == std::string::npos) {
            throw failure("no port in EBISU_TEST_HELPER");
        }
        host = address.substr(0, colon);
        addr.sin_port = htons((uint16_t)number(address.substr(colon + 1)));
        if (inet_pton(AF_INET, host.c_str(), &addr.sin_addr) != 1) {
            throw failure("no IPv4 address in EBISU_TEST_HELPER");
        }
        fd = socket(AF_INET, SOCK_STREAM, 0);
        if (fd < 0 || connect(fd, (sockaddr*)&addr, sizeof(addr)) != 0) {
            std::string why = std::strerror(errno);
            if (fd >= 0) {
                close(fd);
            }
            throw failure("failed to connect to " + address + ": " + why);
        }
    }

    // The words of the answer after "ok".
    std::vector<std::string> call(const std::string& request) {
        std::lock_guard<std::mutex> guard(lock);
        std::string out = request + "\n";
        size_t sent = 0;
        while (sent < out.size()) {
            ssize_t n = send(fd, out.data() + sent, out.size() - sent, SEND_FLAGS);
            if (n <= 0) {
                throw failure("failed to send " + request);
            }
            sent += (size_t)n;
        }
        size_t end;
        while ((end = buffered.find('\n')) == std::string::npos) {
            char chunk[1024];
            ssize_t n = recv(fd, chunk, sizeof(chunk), 0);
            if (n <= 0) {
                throw failure("no answer to " + request);
            }
            buffered.append(chunk, (size_t)n);
        }
        std::vector<std::string> words = wire::split(buffered.substr(0, end));
        buffered.erase(0, end + 1);
        if (!words.empty() && words[0] == "ok") {
            words.erase(words.begin());
            return words;
        }
        if (words.size() == 2 && words[0] == "error") {
            throw failure(text(words[1]));
        }
        throw failure("an answer of neither ok nor error to " + request);
    }

    std::string host;

private:
#if defined(MSG_NOSIGNAL)
    static const int SEND_FLAGS = MSG_NOSIGNAL;
#else
    static const int SEND_FLAGS = 0;
#endif
    int fd = -1;
    std::mutex lock;
    std::string buffered;
};

Helper& helper()
{
    static Helper instance;
    return instance;
}

// The answer to a call, of the words it is said to have.
std::vector<std::string> call(const std::string& request, size_t words)
{
    std::vector<std::string> answer = helper().call(request);
    if (answer.size() != words) {
        throw failure("an answer of " + std::to_string(answer.size()) + " words to " +
                request);
    }
    return answer;
}

std::string flag(bool value)
{
    return value ? "1" : "0";
}

Pin pin_of(const std::string& word)
{
    std::string data = text(word);
    Pin pin;
    if (data.size() != pin.size()) {
        throw failure("a pin of " + std::to_string(data.size()) + " bytes");
    }
    std::memcpy(pin.data(), data.data(), pin.size());
    return pin;
}

} // namespace

int64_t now()
{
    static const int64_t seconds = number(call("now", 1)[0]);
    return seconds;
}

const std::string& ca_pem()
{
    static const std::string pem = text(call("ca", 1)[0]);
    return pem;
}

const char* servers_host()
{
    return helper().host.c_str();
}

struct Certificate::Impl {
    std::string id;
    ~Impl() {
        try {
            call("free_certificate " + id, 0);
        } catch (const std::exception&) {
            // The helper has gone, and what it made with it.
        }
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
    impl->id = call("certificate " + wire::hex(name) + " " + std::to_string(not_before) +
            " " + std::to_string(not_after) + " " + flag(self_signed) + " " +
            flag(alt_name) + " " + wire::hex(alt_names), 1)[0];
}

Pin Certificate::pin() const
{
    return pin_of(call("pin " + impl->id, 1)[0]);
}

Pin Certificate::public_key_pin() const
{
    return pin_of(call("public_key_pin " + impl->id, 1)[0]);
}

struct TlsServer::Impl {
    std::string id;
    uint16_t port = 0;

    Impl(const ServerSpec& spec, const std::string& tickets_of) {
        std::vector<std::string> made = call("server " + spec.certificate.impl->id + " " +
                std::to_string((int)spec.serve) + " " + wire::hex(spec.payload) + " " +
                std::to_string(spec.alert) + " " + std::to_string(spec.connections) + " " +
                std::to_string((int)spec.min_version) + " " +
                std::to_string((int)spec.max_version) + " " + wire::hex(spec.ciphers) + " " +
                flag(spec.server_preference) + " " + flag(spec.plain) + " " +
                flag(spec.note_name) + " " + tickets_of, 2);
        id = made[0];
        port = (uint16_t)number(made[1]);
    }

    ~Impl() {
        try {
            call("free_server " + id, 0);
        } catch (const std::exception&) {
            // The helper has gone, and what it made with it.
        }
    }
};

TlsServer::TlsServer(const ServerSpec& spec)
    : impl(new Impl(spec, "0"))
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
    impl.reset(new Impl(spec, "0"));
}

TlsServer::TlsServer(const ServerSpec& spec, const TlsServer& other)
    : impl(new Impl(spec, other.impl->id))
{
}

TlsServer::~TlsServer() = default;

uint16_t TlsServer::port() const
{
    return impl->port;
}

int TlsServer::handshakes() const
{
    return (int)number(call("handshakes " + impl->id, 1)[0]);
}

void TlsServer::release()
{
    call("release " + impl->id, 0);
}

bool TlsServer::progress(bool* went)
{
    std::vector<std::string> answer = call("progress " + impl->id, 2);
    if (answer[0] != "1") {
        return false;
    }
    *went = answer[1] == "1";
    return true;
}

std::string TlsServer::name_sent() const
{
    return text(call("name_sent " + impl->id, 1)[0]);
}

std::vector<bool> TlsServer::resumptions() const
{
    std::string each = call("resumptions " + impl->id, 1)[0];
    std::vector<bool> resumed;
    if (each != "-") {
        for (char c : each) {
            resumed.push_back(c == '1');
        }
    }
    return resumed;
}

} // namespace tls_test
