// The servers of tls_test_server.h, and their certificates, for a test that
// runs where OpenSSL isn't, as on an ESP32 in QEMU: tls_test_server.cpp makes
// them here, on this machine's loopback, as for a test of this machine's, and
// the test asks for them over a connection of its own to this program, as
// tls_test_remote.cpp does, in the calls tls_test_wire.h has.
//
// It listens on the loopback, at a port of its own, which it prints as a line
// "port <n>", and serves each connection to it in turn, until it is killed.
// What a connection made goes with it.
//
//   tls_test_helper
#include "tls_test_server.h"
#include "tls_test_wire.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <signal.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

using namespace tls_test;

namespace {

// The connection's lines, and its answers.
class Connection {
public:
    explicit Connection(int fd) : fd(fd) {}

    // The next line, false once the test has gone.
    bool read_line(std::string* line) {
        for (;;) {
            size_t end = buffered.find('\n');
            if (end != std::string::npos) {
                *line = buffered.substr(0, end);
                buffered.erase(0, end + 1);
                return true;
            }
            char chunk[4096];
            ssize_t n = recv(fd, chunk, sizeof(chunk), 0);
            if (n < 0 && errno == EINTR) {
                continue;
            }
            if (n <= 0) {
                return false;
            }
            buffered.append(chunk, (size_t)n);
        }
    }

    bool write_line(const std::string& line) {
        std::string out = line + "\n";
        size_t sent = 0;
        while (sent < out.size()) {
            ssize_t n = send(fd, out.data() + sent, out.size() - sent, 0);
            if (n < 0 && errno == EINTR) {
                continue;
            }
            if (n <= 0) {
                return false;
            }
            sent += (size_t)n;
        }
        return true;
    }

private:
    int fd;
    std::string buffered;
};

long long number(const std::string& word)
{
    char* end = nullptr;
    errno = 0;
    long long value = std::strtoll(word.c_str(), &end, 10);
    if (word.empty() || *end != '\0' || errno != 0) {
        throw std::runtime_error("not a number: " + word);
    }
    return value;
}

std::string text(const std::string& word)
{
    std::string data;
    if (!wire::unhex(word, &data)) {
        throw std::runtime_error("not hex: " + word);
    }
    return data;
}

std::string pin_hex(const Pin& pin)
{
    return wire::hex(std::string(pin.begin(), pin.end()));
}

// What one connection made, by the numbers it gave them.
struct Made {
    long long next = 1;
    std::map<long long, Certificate> certificates;
    std::map<long long, std::unique_ptr<TlsServer>> servers;

    Certificate& certificate(const std::string& word) {
        auto found = certificates.find(number(word));
        if (found == certificates.end()) {
            throw std::runtime_error("no certificate " + word);
        }
        return found->second;
    }

    TlsServer& server(const std::string& word) {
        auto found = servers.find(number(word));
        if (found == servers.end()) {
            throw std::runtime_error("no server " + word);
        }
        return *found->second;
    }
};

// The answer to a call, without "ok".
std::string answer(Made& made, const std::vector<std::string>& w)
{
    const std::string& call = w.empty() ? std::string() : w[0];
    auto want = [&w, &call](size_t arguments) {
        if (w.size() != arguments + 1) {
            throw std::runtime_error(call + " takes " + std::to_string(arguments) +
                    " arguments");
        }
    };
    if (call == "now") {
        want(0);
        return std::to_string(now());
    }
    if (call == "ca") {
        want(0);
        return wire::hex(ca_pem());
    }
    if (call == "certificate") {
        want(6);
        long long id = made.next++;
        made.certificates.emplace(id, Certificate(text(w[1]), number(w[2]), number(w[3]),
                    number(w[4]) != 0, number(w[5]) != 0, text(w[6])));
        return std::to_string(id);
    }
    if (call == "pin") {
        want(1);
        return pin_hex(made.certificate(w[1]).pin());
    }
    if (call == "public_key_pin") {
        want(1);
        return pin_hex(made.certificate(w[1]).public_key_pin());
    }
    if (call == "free_certificate") {
        want(1);
        made.certificates.erase(number(w[1]));
        return "";
    }
    if (call == "server") {
        want(12);
        ServerSpec spec;
        spec.certificate = made.certificate(w[1]);
        spec.serve = static_cast<Serve>(number(w[2]));
        spec.payload = text(w[3]);
        spec.alert = (int)number(w[4]);
        spec.connections = (int)number(w[5]);
        spec.min_version = static_cast<Version>(number(w[6]));
        spec.max_version = static_cast<Version>(number(w[7]));
        spec.ciphers = text(w[8]);
        spec.server_preference = number(w[9]) != 0;
        spec.plain = number(w[10]) != 0;
        spec.note_name = number(w[11]) != 0;
        long long id = made.next++;
        std::unique_ptr<TlsServer> server(number(w[12]) == 0 ? new TlsServer(spec) :
                new TlsServer(spec, made.server(w[12])));
        uint16_t port = server->port();
        made.servers.emplace(id, std::move(server));
        return std::to_string(id) + " " + std::to_string(port);
    }
    if (call == "handshakes") {
        want(1);
        return std::to_string(made.server(w[1]).handshakes());
    }
    if (call == "release") {
        want(1);
        made.server(w[1]).release();
        return "";
    }
    if (call == "progress") {
        want(1);
        bool went = false;
        bool did = made.server(w[1]).progress(&went);
        return std::string(did ? "1" : "0") + " " + (went ? "1" : "0");
    }
    if (call == "name_sent") {
        want(1);
        return wire::hex(made.server(w[1]).name_sent());
    }
    if (call == "resumptions") {
        want(1);
        std::string each;
        for (bool resumed : made.server(w[1]).resumptions()) {
            each += resumed ? '1' : '0';
        }
        return each.empty() ? "-" : each;
    }
    if (call == "free_server") {
        want(1);
        made.servers.erase(number(w[1]));
        return "";
    }
    throw std::runtime_error("no call " + call);
}

void serve(int fd)
{
    Connection connection(fd);
    Made made;
    std::string line;
    while (connection.read_line(&line)) {
        std::string reply;
        try {
            std::string result = answer(made, wire::split(line));
            reply = result.empty() ? "ok" : "ok " + result;
        } catch (const std::exception& e) {
            std::fprintf(stderr, "tls_test_helper: %s: %s\n", line.c_str(), e.what());
            reply = "error " + wire::hex(e.what());
        }
        if (!connection.write_line(reply)) {
            break;
        }
    }
}

} // namespace

int main()
{
    // A write to a test that has gone.
    signal(SIGPIPE, SIG_IGN);
    int listener = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in addr;
    std::memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t length = sizeof(addr);
    if (listener < 0 || bind(listener, (sockaddr*)&addr, sizeof(addr)) != 0 ||
            getsockname(listener, (sockaddr*)&addr, &length) != 0 || listen(listener, 1) != 0) {
        std::perror("tls_test_helper: listen");
        return 1;
    }
    std::printf("port %u\n", (unsigned)ntohs(addr.sin_port));
    std::fflush(stdout);
    for (;;) {
        int fd = accept(listener, nullptr, nullptr);
        if (fd < 0) {
            if (errno == EINTR) {
                continue;
            }
            std::perror("tls_test_helper: accept");
            return 1;
        }
        serve(fd);
        close(fd);
    }
}
